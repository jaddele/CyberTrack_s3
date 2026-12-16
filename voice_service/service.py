"""Local Chinese transcription server for the CyberTrack S3 car."""

import argparse
import asyncio
import io
import json
import logging
import wave
from pathlib import Path

import websockets

from capture import RawPcmCapture
from deepseek_intent import DeepSeekComparison, MODEL as DEEPSEEK_MODEL, load_key
from drive import parse_drive
from smart_drive import BUDGET, DeepSeekDrive, StopMonitor, candidate, quick_stop
from audio_processing import prepare_pcm_for_recognition
from protocol import AudioSegmenter, FRAME_BYTES, SAMPLE_RATE


LOG = logging.getLogger("cybertrack.voice")


def transcribe_utterance(model, pcm):
    wav_file = io.BytesIO()
    with wave.open(wav_file, "wb") as wav:
        wav.setnchannels(1)
        wav.setsampwidth(2)
        wav.setframerate(SAMPLE_RATE)
        wav.writeframes(prepare_pcm_for_recognition(pcm))
    wav_file.seek(0)
    segments, _info = model.transcribe(
        wav_file,
        language="zh",
        vad_filter=True,
        beam_size=1,
        condition_on_previous_text=False,
        no_speech_threshold=0.7,
    )
    return "".join(segment.text for segment in segments).strip()


async def serve_client(websocket, model, segmenter=None, capture=None, comparison=None,
                       stream=None, subtitles_only=False, smart=None, dialogue=None):
    segmenter = segmenter or AudioSegmenter()
    utterances = asyncio.Queue(maxsize=2)
    outgoing = asyncio.Queue(maxsize=12)
    last_diagnostic_log = 0.0
    timed_session = None
    sequence = 0
    reply_id = 0
    decision = None
    monitor = None
    if smart and not subtitles_only and hasattr(stream, "backend"):
        monitor = StopMonitor(stream.backend.short_window)

    def next_reply_id():
        nonlocal reply_id
        reply_id += 1
        return reply_id

    async def urgent_stop(start_ms, end_ms):
        if dialogue:
            dialogue.interrupt()
        if decision:
            decision.cancel()
        await outgoing.put({"type": "transcript", "id": next_reply_id(), "text": "停车",
                            "drive": {"action": "S", "ms": 0, "start": start_ms, "end": end_ms}})
        LOG.info("Local short-window stop: request=S")

    async def monitor_stops():
        try:
            await monitor.run(urgent_stop)
        except Exception:
            LOG.error("Stop monitor failed, disconnecting")
            await websocket.close(code=1011, reason="Stop monitor failed")

    async def send_messages():
        while True:
            message = await outgoing.get()
            await websocket.send(message if isinstance(message, bytes)
                                 else json.dumps(message, ensure_ascii=False))

    async def publish(text, start_ms, end_ms, number, newest, started):
        nonlocal decision
        drive = parse_drive(text) if start_ms is not None else None
        if smart and start_ms is not None and quick_stop(text):
            drive = {"action": "S", "ms": 0}
        # Do not let an older result start the car or replace a newer caption.
        # A stop always wins, including when two cloud requests finish out of order.
        if stream and number != newest and (not drive or drive["action"] != "S"):
            return
        if decision and not decision.done():
            decision.cancel()
        if dialogue:
            dialogue.interrupt()
        turn = next_reply_id()
        reply = {"type": "transcript", "text": text[:120],
                 "id": turn if stream else number}
        stationary = dialogue and dialogue.stationary
        if not stationary and not subtitles_only and drive and (drive["action"] == "S" or number == newest):
            reply["drive"] = dict(drive, start=start_ms, end=end_ms)
            if dialogue and drive["action"] != "S":
                dialogue.moved(turn, number)
            if monitor:
                monitor.arm(drive["ms"])
        await outgoing.put(reply)
        if comparison is not None and start_ms is not None:
            comparison.submit(number, text, drive)
        LOG.info("Sentence %d: recognition %.0f ms, request=%s", number,
                 (asyncio.get_running_loop().time() - started) * 1000,
                 reply.get("drive", {}).get("action", "subtitle"))
        if (dialogue and not drive and start_ms is not None and number == stream.number
                and not candidate(text) and not subtitles_only):
            dialogue.submit(text, number, reply["id"], stream, outgoing, next_reply_id, started)
        if (not smart or not stream or subtitles_only or stationary or drive or start_ms is None
                or number != stream.number or not candidate(text)):
            return
        # Never occupy an ASR worker waiting on a cloud decision.
        decision = asyncio.create_task(finish_intent(text, start_ms, end_ms, number, started))

    async def finish_intent(text, start_ms, end_ms, number, started):
        result, source = await smart.decide(text, started)
        elapsed = asyncio.get_running_loop().time() - started
        if stream.number != number or outgoing.full() or (dialogue and dialogue.stationary):
            LOG.info("Sentence %d: AI superseded", number)
            return
        if elapsed >= BUDGET:
            result, source = None, "timeout"
        turn = next_reply_id()
        feedback = {"type": "transcript", "id": turn, "text": text}
        if result:
            action, duration = result
            feedback["drive"] = {"action": action, "ms": duration, "start": start_ms, "end": end_ms}
            if dialogue:
                dialogue.moved(turn, number)
            if monitor:
                monitor.arm(duration)
        else:
            reason = {"timeout": "超时", "busy": "忙"}.get(source, "未确认")
            feedback["text"] = f"{text}  [AI{reason}，未执行]"
        outgoing.put_nowait(feedback)
        LOG.info("Sentence %d: AI %s %.0f ms, request=%s", number, source, elapsed * 1000,
                 result or "none")

    async def recognize_audio():
        if stream:
            try:
                await stream.run(outgoing, publish)
            except Exception as error:
                # Never log headers, credentials or provider payloads.
                cause = error
                while isinstance(cause, ExceptionGroup):
                    cause = cause.exceptions[0]
                LOG.error("Streaming failed (%s), closing car session", type(cause).__name__)
                await websocket.close(code=1011, reason="ASR unavailable")
            return
        while True:
            pcm, start_ms, end_ms, number = await utterances.get()
            try:
                started = asyncio.get_running_loop().time()
                text = await asyncio.to_thread(transcribe_utterance, model, pcm)
                if text:
                    await publish(text, start_ms, end_ms, number, sequence, started)
            except Exception:
                LOG.exception("Transcription failed")
                await outgoing.put({"type": "error", "fatal": True, "message": "语音识别失败"})
            finally:
                utterances.task_done()

    sender = asyncio.create_task(send_messages())
    recognizer = asyncio.create_task(recognize_audio())
    stopper = asyncio.create_task(monitor_stops()) if monitor else None
    await outgoing.put({"type": "hello", "ready": True, "protocol": 1,
                        "voice_drive": 0 if subtitles_only else 1})
    try:
        async for message in websocket:
            if isinstance(message, bytes):
                # New cars prepend their own millis() to PCM. Keep legacy 640-byte
                # streams subtitle-only. Never mix the formats within an utterance.
                timed = len(message) == FRAME_BYTES + 4
                if (not timed and len(message) != FRAME_BYTES) or (
                    timed_session is not None and timed_session != timed
                ):
                    await outgoing.put({"type": "error", "message": "PCM 帧长度错误"})
                    continue
                timed_session = timed
                stamp = int.from_bytes(message[:4], "little") if timed else None
                if timed:
                    message = message[4:]
                if capture is not None:
                    result = capture.push(message)
                    if result:
                        capture.publish(result)
                        LOG.info(
                            "Microphone recording complete: %s",
                            result,
                        )
                if stream:
                    if monitor:
                        monitor.feed(message, stamp)
                    try:
                        stream.incoming.put_nowait((message, stamp))
                    except asyncio.QueueFull:
                        LOG.error("PCM backlog, dropping session")
                        await websocket.close(code=1011, reason="PCM backlog")
                        return
                    continue
                pcm = segmenter.push(message, asyncio.get_running_loop().time() * 1000, stamp)
                if pcm:
                    sequence += 1
                    start_ms = segmenter.utterance_start_ms
                    if utterances.full():
                        await outgoing.put({"type": "error", "message": "识别忙，丢弃了一段音频"})
                    else:
                        utterances.put_nowait((pcm, start_ms, stamp, sequence))
                        LOG.info(
                            "Voice segment queued for recognition: %.2f s",
                            len(pcm) / (SAMPLE_RATE * 2),
                        )
                continue

            try:
                command = json.loads(message)
            except (TypeError, json.JSONDecodeError):
                await outgoing.put({"type": "error", "message": "消息格式错误"})
                continue
            if not isinstance(command, dict):
                await outgoing.put({"type": "error", "message": "消息格式错误"})
                continue
            if command.get("type") == "ping":
                if dialogue:
                    dialogue.ping(command, stream, outgoing)
                diag = command.get("diag")
                now = asyncio.get_running_loop().time()
                if isinstance(diag, dict) and now - last_diagnostic_log >= 5:
                    LOG.info("Device diagnostics: loop_ms=%s mic=%s display=%s phase=%s",
                             diag.get("loop_ms"), diag.get("mic"),
                             diag.get("display"), diag.get("phase"))
                    last_diagnostic_log = now
                await outgoing.put({"type": "pong", "id": command.get("id")})
            elif command.get("type") == "record":
                seconds = command.get("seconds", 10)
                if capture is None:
                    await outgoing.put({"type": "error", "message": "录音功能不可用"})
                elif (
                    isinstance(seconds, bool)
                    or not isinstance(seconds, int)
                    or not capture.start(seconds)
                ):
                    await outgoing.put(
                        {"type": "error", "message": "录音正在进行，或时长需为 1 到 10 秒"}
                    )
                else:
                    capture.add_listener(outgoing)
                    await outgoing.put(
                        {"type": "recording", "status": "started", "seconds": seconds}
                    )
                    LOG.info("Manual microphone capture started (%d s)", seconds)
            else:
                await outgoing.put({"type": "error", "message": "未知消息类型"})
    except websockets.ConnectionClosed:
        LOG.info("Car disconnected")
    finally:
        if capture is not None:
            capture.remove_listener(outgoing)
        tasks = [task for task in (sender, recognizer, decision, stopper,
                                   dialogue.pending if dialogue else None) if task]
        for task in tasks:
            task.cancel()
        await asyncio.gather(*tasks, return_exceptions=True)


async def run_server(host, port, model_name, model_path, comparison=None, backend=None,
                     subtitles_only=False, smart=None, car_ip=None, chat=False, stream_reply=False):
    model = None
    if backend:
        from streaming import StreamSession, load_speech_score
        score = load_speech_score()
        LOG.info("Local Silero VAD + %s", type(backend).__name__)
    else:
        from faster_whisper import WhisperModel
        LOG.info("Loading Whisper model %s on CPU (int8)", model_name)
        model = WhisperModel(
            model_name,
            device="cpu",
            compute_type="int8",
            download_root=str(model_path) if model_path else None,
        )
    capture = RawPcmCapture(Path(__file__).resolve().parent / "recordings")
    if chat:
        from dialogue import Dialogue, synthesize
        try:
            ack = await asyncio.to_thread(synthesize, "好的")
            LOG.info("M09 local speech ready, waiting for car playback capability")
        except Exception as error:
            ack = None
            LOG.warning("M09 local speech unavailable (%s), keeping control online", type(error).__name__)

    async def handler(websocket):
        if smart and websocket.remote_address[0] != car_ip:
            await websocket.close(code=1008, reason="Not the configured car")
            return
        stream = StreamSession(backend, score) if backend else None
        await serve_client(websocket, model, capture=capture, comparison=comparison,
                           stream=stream, subtitles_only=subtitles_only, smart=smart,
                           dialogue=Dialogue(smart.key, ack, stream_reply) if chat else None)
    async with websockets.serve(
        handler, host, port, ping_interval=10, ping_timeout=10,
        max_size=FRAME_BYTES + 32, max_queue=4,
    ):
        LOG.info("Ready. Connect the car to ws://<this-computer-ip>:%d", port)
        worker = None
        if comparison:
            worker = asyncio.create_task(comparison.run())
        if smart:
            worker = asyncio.create_task(smart.warm_up())
        try:
            await asyncio.Future()
        finally:
            if worker is not None:
                worker.cancel()
                await asyncio.gather(worker, return_exceptions=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--model", default="small")
    parser.add_argument("--model-path", type=Path, default=None)
    parser.add_argument("--asr", choices=("whisper", "paraformer", "xiaozhi"), default="whisper")
    parser.add_argument("--subtitles-only", action="store_true", help="Send no motion requests")
    parser.add_argument("--deepseek-drive", action="store_true", help="M08 limited voice control")
    parser.add_argument("--dialogue", action="store_true", help="M09 chat and local TTS")
    parser.add_argument("--stream-reply", action="store_true", help="Speak the first complete sentence early")
    parser.add_argument("--car-ip", help="M08 trusted car IPv4 on this LAN")
    parser.add_argument("--deepseek-comparison", action="store_true",
                        help="Send short car-addressed transcripts to DeepSeek for log-only comparison")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    comparison = None
    smart = None
    if args.dialogue and not args.deepseek_drive:
        parser.error("M09 requires --deepseek-drive")
    if args.stream_reply and not args.dialogue:
        parser.error("--stream-reply requires --dialogue")
    if args.deepseek_drive:
        from ipaddress import IPv4Address
        if args.asr != "paraformer" or args.subtitles_only or args.deepseek_comparison:
            parser.error("M08 requires --asr paraformer without comparison or subtitles-only")
        if not args.car_ip:
            parser.error("M08 requires --car-ip")
        try:
            IPv4Address(args.car_ip)
        except ValueError:
            parser.error("Invalid car IPv4 address")
        key = load_key()
        if not key:
            parser.error("Set DEEPSEEK_API_KEY or voice_service/.env.deepseek")
        smart = DeepSeekDrive(key)
        LOG.info("M08 DeepSeek drive enabled (%s), car %s", DEEPSEEK_MODEL, args.car_ip)
    backend = None
    if args.asr == "xiaozhi":
        from open_asr import XiaoZhi
        backend = XiaoZhi()
        # Some XiaoZhi servers remove punctuation, including question marks.
        args.subtitles_only = True
    elif args.asr == "paraformer":
        from open_asr import Paraformer
        try:
            backend = Paraformer(review=args.dialogue)
        except (ImportError, FileNotFoundError, ValueError) as error:
            parser.error(f"{error}. Run voice_service/setup_m07.ps1")
    if args.deepseek_comparison:
        key = load_key()
        if not key:
            parser.error("Set DEEPSEEK_API_KEY or voice_service/.env.deepseek")
        comparison = DeepSeekComparison(key)
        LOG.info("DeepSeek comparison enabled (%s)", DEEPSEEK_MODEL)
    if args.subtitles_only:
        LOG.info("Subtitles only: voice motion commands disabled")
    try:
        asyncio.run(run_server(args.host, args.port, args.model, args.model_path,
                               comparison, backend, args.subtitles_only, smart, args.car_ip,
                               args.dialogue, args.stream_reply))
    except KeyboardInterrupt:
        LOG.info("Server stopped")


if __name__ == "__main__":
    main()
