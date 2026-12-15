"""Replay a local WAV through an isolated M07 loopback server. No car or cloud."""

import argparse
import asyncio
import json
from pathlib import Path
import wave

import websockets

from open_asr import Paraformer
from protocol import FRAME_BYTES, FRAME_MS, SAMPLE_RATE
from service import serve_client
from streaming import StreamSession, load_speech_score


async def replay(path):
    with wave.open(str(path)) as wav:
        if (wav.getnchannels(), wav.getframerate(), wav.getsampwidth()) != (1, SAMPLE_RATE, 2):
            raise ValueError("Expected 16 kHz mono 16-bit PCM")
        audio = wav.readframes(wav.getnframes())
    audio += bytes(-len(audio) % FRAME_BYTES + 40 * FRAME_BYTES)
    session = StreamSession(Paraformer(), load_speech_score())
    clock = asyncio.get_running_loop().time
    async with websockets.serve(
        lambda ws: serve_client(ws, None, stream=session, subtitles_only=True), "127.0.0.1", 0
    ) as server:
        url = f"ws://127.0.0.1:{server.sockets[0].getsockname()[1]}"
        async with websockets.connect(url) as client:
            await client.recv()
            start = clock()

            async def transmit():
                for index in range(len(audio) // FRAME_BYTES):
                    stamp = index * FRAME_MS
                    await asyncio.sleep(max(0, start + stamp / 1000 - clock()))
                    offset = index * FRAME_BYTES
                    await client.send(stamp.to_bytes(4, "little") + audio[offset:offset + FRAME_BYTES])
                    if index % 50 == 0:
                        await client.send(json.dumps({"type": "ping", "id": index}))
                await asyncio.sleep(1)
                await client.close()

            run = asyncio.create_task(transmit())
            async for data in client:
                event = json.loads(data)
                if event["type"] == "transcript":
                    print(round((clock() - start) * 1000), "ms",
                          "final" if event["id"] else "partial", event["text"], flush=True)
            await run


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("wav", type=Path)
    asyncio.run(replay(parser.parse_args().wav))
