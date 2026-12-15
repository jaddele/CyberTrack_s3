"""Local Chinese transcription server for the CyberTrack S3 car."""

import argparse
import asyncio
import io
import json
import logging
import wave
from pathlib import Path

import websockets
from faster_whisper import WhisperModel

from capture import RawPcmCapture
from deepseek_intent import DeepSeekComparison, MODEL as DEEPSEEK_MODEL, load_key
from drive import parse_drive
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


async def serve_client(websocket, model, segmenter=None, capture=None, comparison=None):
    segmenter = segmenter or AudioSegmenter()
    utterances = asyncio.Queue(maxsize=2)
    outgoing = asyncio.Queue(maxsize=12)
    last_diagnostic_log = 0.0
    timed_session = None
    sequence = 0

    async def send_messages():
        while True:
            message = await outgoing.get()
            await websocket.send(json.dumps(message, ensure_ascii=False))

    async def recognize_audio():
        while True:
            pcm, start_ms, end_ms, number = await utterances.get()
            try:
                started = asyncio.get_running_loop().time()
                text = await asyncio.to_thread(transcribe_utterance, model, pcm)
                if text:
                    reply = {"type": "transcript", "text": text, "id": number}
                    drive = parse_drive(text) if start_ms is not None else None
                    # A later completed utterance may be a stop. Never start a
                    # direction from an earlier turn still waiting for Whisper.
                    if drive and (drive["action"] == "S" or number == sequence):
                        reply["drive"] = dict(drive, start=start_ms, end=end_ms)
                    await outgoing.put(reply)
                    if comparison is not None and start_ms is not None:
                        comparison.submit(number, text, drive)
                    LOG.info("Sentence %d: recognition %.0f ms, request=%s", number,
                             (asyncio.get_running_loop().time() - started) * 1000,
                             reply.get("drive", {}).get("action", "subtitle"))
            except Exception:
                LOG.exception("Transcription failed")
                await outgoing.put({"type": "error", "fatal": True, "message": "语音识别失败"})
            finally:
                utterances.task_done()

    sender = asyncio.create_task(send_messages())
    recognizer = asyncio.create_task(recognize_audio())
    await outgoing.put({"type": "hello", "ready": True, "protocol": 1, "voice_drive": 1})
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
            if command.get("type") == "ping":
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
    finally:
        if capture is not None:
            capture.remove_listener(outgoing)
        sender.cancel()
        recognizer.cancel()
        await asyncio.gather(sender, recognizer, return_exceptions=True)


async def run_server(host, port, model_name, model_path, comparison=None):
    LOG.info("Loading Whisper model %s on CPU (int8)", model_name)
    model = WhisperModel(
        model_name,
        device="cpu",
        compute_type="int8",
        download_root=str(model_path) if model_path else None,
    )
    capture = RawPcmCapture(Path(__file__).resolve().parent / "recordings")
    handler = lambda websocket: serve_client(
        websocket, model, capture=capture, comparison=comparison
    )
    async with websockets.serve(
        handler, host, port, ping_interval=10, ping_timeout=10,
        max_size=FRAME_BYTES + 32, max_queue=4,
    ):
        LOG.info("Ready. Connect the car to ws://<this-computer-ip>:%d", port)
        worker = asyncio.create_task(comparison.run()) if comparison else None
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
    parser.add_argument("--deepseek-comparison", action="store_true",
                        help="Send short car-addressed transcripts to DeepSeek for log-only comparison")
    args = parser.parse_args()
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    comparison = None
    if args.deepseek_comparison:
        key = load_key()
        if not key:
            parser.error("Set DEEPSEEK_API_KEY or voice_service/.env.deepseek")
        comparison = DeepSeekComparison(key)
        LOG.info("DeepSeek comparison enabled (%s)", DEEPSEEK_MODEL)
    try:
        asyncio.run(run_server(args.host, args.port, args.model, args.model_path, comparison))
    except KeyboardInterrupt:
        LOG.info("Server stopped")


if __name__ == "__main__":
    main()
