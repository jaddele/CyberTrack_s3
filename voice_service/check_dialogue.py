"""M09 loopback test with real ASR and speech, optional simulated model."""
import argparse
import asyncio
import json
import struct
import time
from contextlib import ExitStack
from unittest.mock import patch

import numpy as np
import websockets

from deepseek_intent import load_key
from dialogue import Dialogue, MAX_BYTES, synthesize
from open_asr import Paraformer
from service import serve_client
from smart_drive import DeepSeekDrive
from streaming import StreamSession, load_speech_score


async def test_turn(car, prompt, stamp, parts=1):
    # Attenuate the synthetic voice before the service's normal microphone gain.
    samples = np.frombuffer(await asyncio.to_thread(synthesize, prompt), dtype="<i2")
    speech = (samples // 16).astype("<i2").tobytes()
    pcm = bytes(16000) + speech + bytes(32000)
    synth_end = 16000 + len(speech)
    speech_sent_at = None

    async def transmit():
        nonlocal stamp, speech_sent_at
        start = time.monotonic()
        for offset in range(0, len(pcm), 640):
            await asyncio.sleep(max(0, start + offset / 32000 - time.monotonic()))
            if offset < synth_end <= offset + 640:
                speech_sent_at = time.monotonic()
            await car.send(struct.pack("<I", stamp) + pcm[offset:offset + 640].ljust(640, b"\0"))
            stamp += 20

    tx = asyncio.create_task(transmit())
    try:
        await receive_audio(car, parts, lambda: speech_sent_at)
        await tx
        return stamp
    finally:
        tx.cancel()
        await asyncio.gather(tx, return_exceptions=True)


async def receive_audio(car, parts, speech_sent_at):
    audio = bytearray()
    turn = None
    caption = None
    first_playable = True
    async with asyncio.timeout(45):
        while True:
            message = await car.recv()
            if isinstance(message, str):
                result = json.loads(message)
                if "drive" in result or result["type"] == "error":
                    raise RuntimeError("Unexpected control or error")
                if result.get("id"):
                    turn = result["id"]
                    caption = result["text"]
                    print("caption:", caption, flush=True)
                    if "不可用" in caption or "余额不足" in caption or "播报中断" in caption:
                        raise RuntimeError("Dialogue reported: " + caption)
                continue
            reply_id, offset, total = struct.unpack("<III", message[:12])
            if reply_id != turn or offset != len(audio) or not 0 < total <= MAX_BYTES:
                raise RuntimeError("Mismatched reply ID or PCM offset")
            audio.extend(message[12:])
            if len(audio) == total:
                if not caption.startswith("小智：") or not any(audio):
                    raise RuntimeError("No text or silent reply")
                duration = len(audio) / 32000
                start = speech_sent_at()
                if start is None:
                    raise RuntimeError("Reply arrived before the test question finished")
                elapsed = time.monotonic() - start
                if first_playable:
                    first_playable = False
                    print(f"First playable PCM after synthetic speech frames: {elapsed:.2f}s", flush=True)
                print(f"Received {duration:.2f}s of speech at {elapsed:.2f}s", flush=True)
                parts -= 1
                if parts == 0:
                    return
                await asyncio.sleep(duration)
                await car.send(json.dumps({"type": "ping", "reply_pcm": 1, "played": turn}))
                audio.clear()


async def main(stream_reply, simulate):
    key = "simulated" if simulate else load_key()
    if not key:
        raise SystemExit("Missing local DeepSeek key")
    stream = StreamSession(Paraformer(review=True), load_speech_score())
    chat = Dialogue(key, synthesize("好的"), stream_reply)
    if not simulate:
        print("Using the configured DeepSeek API", flush=True)
    async with websockets.serve(
        lambda ws: serve_client(ws, None, stream=stream, smart=DeepSeekDrive(key), dialogue=chat),
        "127.0.0.1", 0
    ) as server:
        async with websockets.connect(f"ws://127.0.0.1:{server.sockets[0].getsockname()[1]}") as car:
            await car.recv()
            await car.send(json.dumps({"type": "ping", "id": 1, "reply_pcm": 1}))
            await car.recv()
            parts = 2 if simulate and stream_reply else 1
            stamp = await test_turn(car, "小车，你叫什么名字", 10000, parts)
            if not stream_reply and not simulate:
                await test_turn(car, "小车，刚才我问了什么", stamp)


MOCK_SENTENCES = ("我叫小智。", "很高兴认识你。")


async def simulated_stream(*_args):
    for sentence, delay in zip(MOCK_SENTENCES, (1.0, 2.0)):
        await asyncio.sleep(delay)
        yield sentence


def simulated_buffered(*_args):
    time.sleep(3)
    return "".join(MOCK_SENTENCES)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--stream-reply", action="store_true")
    parser.add_argument("--simulate-model", action="store_true")
    args = parser.parse_args()
    with ExitStack() as cleanup:
        if args.simulate_model:
            print("Simulated model: first sentence at 1s, second at 3s")
            cleanup.enter_context(patch("dialogue.answer", simulated_buffered))
            cleanup.enter_context(patch("deepseek_reply.stream_text", simulated_stream))
        asyncio.run(main(args.stream_reply, args.simulate_model))
