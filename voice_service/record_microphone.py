"""Ask the running LAN voice service for a manual raw-microphone capture."""

import argparse
import asyncio
import json

import websockets


async def capture(host, port, seconds):
    uri = f"ws://{host}:{port}"
    async with websockets.connect(uri, open_timeout=5, max_size=4096) as websocket:
        hello = json.loads(await asyncio.wait_for(websocket.recv(), timeout=5))
        if hello.get("type") != "hello" or not hello.get("ready"):
            raise RuntimeError("Voice service is not ready")

        await websocket.send(json.dumps({"type": "record", "seconds": seconds}))
        deadline = asyncio.get_running_loop().time() + seconds + 30
        started = False
        while True:
            remaining = deadline - asyncio.get_running_loop().time()
            if remaining <= 0:
                raise TimeoutError(
                    "Capture timed out; confirm that the car is connected and listening"
                )
            message = json.loads(
                await asyncio.wait_for(websocket.recv(), timeout=remaining)
            )
            if message.get("type") == "recording" and message.get("status") == "started":
                started = True
                print(f"Capturing raw car microphone audio ({message['seconds']} s)...")
            elif message.get("type") == "recording" and message.get("status") == "complete":
                if not started:
                    raise RuntimeError("The service did not confirm that capture started")
                print(f"WAV file: {message['file']}")
                print(f"Duration: {message['seconds']:.1f} s, PCM frames: {message['frames']}")
                summary = (
                    "DC offset: {dc_offset}; AC RMS: {ac_rms}; peak: {peak}; clipping: "
                    "{clip_percent}%; dominant frequency: {dominant_hz} Hz"
                ).format(**message)
                print(summary)
                return
            elif message.get("type") == "error":
                raise RuntimeError(message.get("message", "Voice service returned an error"))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--seconds", type=int, default=10, choices=range(1, 11))
    args = parser.parse_args()
    asyncio.run(capture(args.host, args.port, args.seconds))


if __name__ == "__main__":
    main()
