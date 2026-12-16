"""M09. Only final, addressed turns enter a short text conversation."""

import asyncio
import base64
from collections import deque
from contextlib import aclosing
from datetime import datetime
import json
import logging
from pathlib import Path
import re
import struct
import subprocess
from urllib.error import HTTPError

from deepseek_intent import _request
from smart_drive import candidate, quick_stop

LOG = logging.getLogger("cybertrack.dialogue")
MAX_BYTES = 12 * 32000
CHUNK = 2048
PROMPT = """你是中文小车助手小智。输入是简短对话和电脑本地时间。用普通话自然回答最新一句，
只返回 JSON 对象 {"answer":"一句中文回答"}。最多 32 个字，不用 Markdown、表情或外语缩写。
你没有实时传感器数据，不能声称执行了任何动作。拒绝代替用户下达运动口令，不复述控车口令。"""
STREAM_PROMPT = """你是中文小车助手小智。结合最近的问答，用最多 40 个字回答最新问题。
只输出用于朗读的中文纯文本，先用一个短句直接回答，然后视需要补一短句。使用完整句号。
你没有实时传感器数据或运动权限。不要声称执行了动作，也不要复述控车口令。"""
FIRST_SENTENCE = re.compile(r"^(.+?[。！？!?])")


def dialogue_error(error):
    status = error.code if isinstance(error, HTTPError) else getattr(
        getattr(error, "response", None), "status_code", None)
    return "DeepSeek 余额不足" if status == 402 else "对话暂不可用，请重试"


def addressed(text):
    compact = "".join(text.split()).replace("車", "车")
    if not compact.startswith("小车") or len(compact) > 80:
        return False
    content = compact[2:].strip("，,。.！!？?")
    # Reject even malformed or out-of-range movement prompts on the chat path.
    return bool(content and not quick_stop(text) and not candidate(text)
                and not re.search(r"前进|后退|[左右][转拐]|[往向朝][前后左右]|停车|急停|别动", content))


def conversation_input(history, text):
    payload = {"time": datetime.now().astimezone().isoformat(timespec="minutes"),
               "history": history, "question": text}
    return json.dumps(payload, ensure_ascii=False)


def answer(key, history, text):
    data = _request(conversation_input(history, text), key, PROMPT, 160)
    if not isinstance(data, dict) or set(data) != {"answer"} or not isinstance(data["answer"], str):
        raise ValueError("invalid answer")
    result = " ".join(data["answer"].split())
    if not result or len(result) > 60:
        raise ValueError("invalid answer length")
    return result


def synthesize(text):
    # Plain text only. No shell, SSML, temp file or TTS network request.
    result = subprocess.run(
        ["powershell.exe", "-NoProfile", "-NonInteractive", "-File",
         str(Path(__file__).with_name("speak_local.ps1"))],
        input=base64.b64encode(text.encode("utf-8")) + b"\n", capture_output=True,
        timeout=10, check=True, creationflags=getattr(subprocess, "CREATE_NO_WINDOW", 0))
    pcm = result.stdout
    if not pcm or len(pcm) % 2 or len(pcm) > MAX_BYTES:
        raise ValueError("empty or oversized speech")
    return pcm


def packets(turn, pcm):
    if not turn or not pcm or len(pcm) % 2 or len(pcm) > MAX_BYTES:
        raise ValueError("invalid PCM")
    for offset in range(0, len(pcm), CHUNK):
        yield struct.pack("<III", turn, offset, len(pcm)) + pcm[offset:offset + CHUNK]


class Dialogue:
    """Bounded per-connection history. Only this task sends synthesized speech."""
    def __init__(self, key, ack, stream_reply=False):
        self.key = key
        self.ack = ack
        self.history = deque(maxlen=2)
        self.capable = False
        self.stationary = False
        self.announced = False
        self.pending = None
        self.last_move = None
        self.stream_reply = stream_reply
        self.waiting_for = None
        self.played = asyncio.Event()

    def interrupt(self):
        if self.pending and not self.pending.done():
            self.pending.cancel()
        self.last_move = None

    def moved(self, request_id, number):
        self.last_move = request_id, number

    def ping(self, data, stream, outgoing):
        self.capable = data.get("reply_pcm") == 1
        self.stationary = self.stationary or data.get("chat_only") is True
        if not self.announced:
            LOG.info("M09 handshake: playback=%s stationary=%s", self.capable, self.stationary)
            self.announced = True
        if data.get("played"):
            LOG.info("M09 speaker drained reply %s", data["played"])
            if self.waiting_for is not None and data["played"] == self.waiting_for:
                self.played.set()
        if self.capable and self.ack and self.last_move == (data.get("done"), stream.number):
            turn, number = self.last_move
            self.last_move = None
            self.pending = asyncio.create_task(self.send(turn, self.ack, stream, number, outgoing))

    async def send(self, turn, pcm, stream, number, outgoing):
        for packet in packets(turn, pcm):
            if stream.number != number:
                return
            await outgoing.put(packet)
            # Leave space for heartbeats, captions and high-priority stop.
            await asyncio.sleep(0.012)
        LOG.info("M09 reply %d sent, PCM %.2fs", turn, len(pcm) / 32000)

    def submit(self, text, number, turn, stream, outgoing, allocate_id, started):
        if self.capable and addressed(text):
            if self.stream_reply:
                work = self.respond_stream(text, number, turn, stream, outgoing, allocate_id, started)
            else:
                work = self.respond(text, number, turn, stream, outgoing, started)
            self.pending = asyncio.create_task(work)

    async def respond(self, text, number, turn, stream, outgoing, started):
        async def caption(value):
            if number == stream.number:
                await outgoing.put({"type": "transcript", "id": turn, "text": value})

        try:
            await caption("思考中… " + text)
            model_at = asyncio.get_running_loop().time()
            async with asyncio.timeout(18):
                reply = await asyncio.to_thread(answer, self.key, list(self.history), text)
        except Exception as error:
            LOG.warning("M09 chat failed (%s)", type(error).__name__)
            await caption(dialogue_error(error))
            return
        if stream.number != number:
            return
        self.history.append({"question": text, "answer": reply})
        await caption("小智：" + reply)
        try:
            speech_at = asyncio.get_running_loop().time()
            pcm = await asyncio.to_thread(synthesize, reply)
        except Exception as error:
            LOG.warning("M09 speech failed (%s)", type(error).__name__)
            await caption("播报失败：" + reply)
            return
        loop = asyncio.get_running_loop()
        wire_at = loop.time()
        await self.send(turn, pcm, stream, number, outgoing)
        LOG.info("M09 buffered turn %d: answer %.0f ms synthesis %.0f ms PCM queue %.0f ms since VAD %.0f ms",
                 turn, (speech_at - model_at) * 1000, (wire_at - speech_at) * 1000,
                 (loop.time() - wire_at) * 1000, (loop.time() - started) * 1000)

    async def respond_stream(self, text, number, turn, stream, outgoing, allocate_id, started):
        from deepseek_reply import stream_text

        loop = asyncio.get_running_loop()
        first = ""
        received = ""
        current_id = turn
        first_at = None

        async def caption(value):
            if number == stream.number:
                await outgoing.put({"type": "transcript", "id": current_id, "text": value})

        async def synth(part):
            before = loop.time()
            pcm = await asyncio.to_thread(synthesize, part)
            LOG.info("M09 streaming part %d: synthesis %.0f ms",
                     current_id, (loop.time() - before) * 1000)
            return pcm

        async def send_part(part):
            await self.send(current_id, part, stream, number, outgoing)
            LOG.info("M09 streaming part %d: PCM queued %.0f ms since VAD",
                     current_id, (loop.time() - started) * 1000)

        try:
            await caption("思考中… " + text)
            model_at = loop.time()
            events = stream_text(STREAM_PROMPT, conversation_input(list(self.history), text), self.key)
            async with asyncio.timeout(25), aclosing(events):
                async for delta in events:
                    if number != stream.number:
                        return
                    if first_at is None and delta.strip():
                        first_at = loop.time()
                        LOG.info("M09 streaming turn %d: first text %.0f ms",
                                 turn, (first_at - model_at) * 1000)
                    received += delta
                    if len(received) > 60:
                        raise ValueError("Oversized answer")
                    match = FIRST_SENTENCE.match(received.strip()) if not first else None
                    if match:
                        first = match.group(1)
                        await caption("小智：" + first)
                        pcm = await synth(first)
                        if number != stream.number:
                            return
                        self.waiting_for = turn
                        self.played.clear()
                        await send_part(pcm)
            complete = received.strip()
            if not complete:
                raise ValueError("Empty answer")
            if number != stream.number:
                return
            rest = complete[len(first):].strip()
            if rest:
                pcm = await synth(rest)
                if first:
                    # The board has one audio buffer and a 500 ms echo tail guard.
                    await asyncio.wait_for(self.played.wait(), 15)
                    await asyncio.sleep(0.55)
                if number != stream.number:
                    return
                if first:
                    current_id = allocate_id()
                await caption("小智：" + complete)
                await send_part(pcm)
            if number == stream.number:
                self.history.append({"question": text, "answer": complete})
        except Exception as error:
            LOG.warning("M09 streaming failed (%s)", type(error).__name__)
            await caption("小智：" + received.strip() + " [播报中断]" if received.strip()
                          else dialogue_error(error))
        finally:
            if self.waiting_for == turn:
                self.waiting_for = None
