"""Opt-in M09 smoke test. Real ASR, DeepSeek and local speech. Loopback only."""
import asyncio
import json
import struct
import time

import numpy as np
import websockets

from deepseek_intent import load_key
from dialogue import Dialogue, MAX_BYTES, synthesize
from open_asr import Paraformer
from service import serve_client
from smart_drive import DeepSeekDrive
from streaming import StreamSession, load_speech_score


async def test_turn(car, prompt, stamp):
    # Attenuate the synthetic voice before the service's normal microphone gain.
    samples = np.frombuffer(await asyncio.to_thread(synthesize, prompt), dtype="<i2")
    pcm = bytes(16000) + (samples // 16).astype("<i2").tobytes() + bytes(32000)
    for offset in range(0, len(pcm), 640):
        await car.send(struct.pack("<I", stamp) + pcm[offset:offset + 640].ljust(640, b"\0"))
        stamp += 20
        await asyncio.sleep(0.020)
    audio = bytearray()
    turn = None
    caption = None
    start = time.monotonic()
    async with asyncio.timeout(35):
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
                continue
            reply_id, offset, total = struct.unpack("<III", message[:12])
            if reply_id != turn or offset != len(audio) or not 0 < total <= MAX_BYTES:
                raise RuntimeError("Mismatched reply ID or PCM offset")
            audio.extend(message[12:])
            if len(audio) == total:
                if not caption.startswith("小智：") or not any(audio):
                    raise RuntimeError("No text or silent reply")
                print(f"Received {len(audio) / 32000:.2f}s of speech, "
                      f"last input frame to final packet {time.monotonic() - start:.2f}s")
                return stamp


async def main():
    key = load_key()
    if not key:
        raise SystemExit("Missing local DeepSeek key")
    stream = StreamSession(Paraformer(review=True), load_speech_score())
    chat = Dialogue(key, synthesize("好的"))
    async with websockets.serve(
        lambda ws: serve_client(ws, None, stream=stream, smart=DeepSeekDrive(key), dialogue=chat),
        "127.0.0.1", 0
    ) as server:
        async with websockets.connect(f"ws://127.0.0.1:{server.sockets[0].getsockname()[1]}") as car:
            await car.recv()
            await car.send(json.dumps({"type": "ping", "id": 1, "reply_pcm": 1}))
            await car.recv()
            stamp = await test_turn(car, "小车，你叫什么名字", 10000)
            await test_turn(car, "小车，刚才我问了什么", stamp)


if __name__ == "__main__":
    asyncio.run(main())
