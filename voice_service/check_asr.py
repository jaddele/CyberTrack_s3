"""Replay fixed Mandarin speech locally and report the intent read from each result."""
import asyncio
import json

import numpy as np

from dialogue import synthesize
from drive import parse_drive
from open_asr import Paraformer
from protocol import FRAME_BYTES, SAMPLE_RATE
from smart_drive import candidate, quick_stop
from streaming import StreamSession, load_speech_score


PHRASES = (
    ("小车前进两秒", ("F", 2000)),
    ("小车往左拐一下", ("L", 1000)),
    ("小车后退一秒", ("B", 1000)),
    ("停车", ("S", 0)),
    ("小车前进吗", None),
    ("小车不要前进", None),
    ("小车前进五秒", None),
    ("小车你叫什么名字", None),
)


def intent(text, stamp):
    if stamp is None:
        return None
    if quick_stop(text):
        return "S", 0
    result = parse_drive(text)
    return (result["action"], result["ms"]) if result else candidate(text)


async def replay(backend, score, phrase):
    samples = np.frombuffer(await asyncio.to_thread(synthesize, phrase), dtype="<i2")
    # Scale Windows synthesized speech to the board microphone's PCM range.
    audio = bytes(SAMPLE_RATE) + (samples // 16).astype("<i2").tobytes() + bytes(SAMPLE_RATE * 3)
    session = StreamSession(backend, score)
    results = []
    captions = asyncio.Queue(maxsize=12)

    async def publish(text, start, *_args):
        results.append((text, intent(text, start)))

    loop = asyncio.get_running_loop()
    worker = asyncio.create_task(session.run(captions, publish))
    try:
        started = loop.time()
        for offset in range(0, len(audio), FRAME_BYTES):
            await asyncio.sleep(max(0, started + offset / (2 * SAMPLE_RATE) - loop.time()))
            frame = audio[offset:offset + FRAME_BYTES].ljust(FRAME_BYTES, b"\0")
            await asyncio.wait_for(session.incoming.put((frame, offset * 500 // SAMPLE_RATE)), 2)
        await asyncio.sleep(0.3)
        if worker.done():
            await worker
        return results
    finally:
        worker.cancel()
        await asyncio.gather(worker, return_exceptions=True)


async def main():
    backend = Paraformer(review=True)
    score = load_speech_score()
    for phrase, expected in PHRASES:
        results = await replay(backend, score, phrase)
        actions = [action for _, action in results if action is not None]
        matches = actions == ([expected] if expected else [])
        print(json.dumps({"spoken": phrase, "transcripts_and_intents": results, "expected": expected,
                          "intent_matches": matches}, ensure_ascii=False), flush=True)


if __name__ == "__main__":
    asyncio.run(main())
