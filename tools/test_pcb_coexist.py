"""Local protocol coexistence test. Stub recognizer/decoder; no car, model or recordings."""
import asyncio
import http.client
import importlib.util
from pathlib import Path
import sys
import threading
import time
import types
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "voice_service"))
fake = types.ModuleType("faster_whisper")
fake.WhisperModel = object
sys.modules["faster_whisper"] = fake
import websockets
import json


def load(name, file):
    spec = importlib.util.spec_from_file_location(name, file)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


voice = load("pcb_voice", ROOT / "voice_service/service.py")
vision = load("pcb_vision", ROOT / "vision_service/service.py")


class Model:
    def transcribe(self, *_args, **_kwargs):
        time.sleep(0.25)  # Recognition is deliberately slower than a heartbeat.
        return iter([types.SimpleNamespace(text="你好小车")]), None


class CoexistTest(unittest.IsolatedAsyncioTestCase):
    async def test_pcm_qr_and_heartbeat_at_the_same_time(self):
        qr_server = vision.make_server("127.0.0.1", 0, lambda _: "PCB-01")
        thread = threading.Thread(target=qr_server.serve_forever, daemon=True)
        thread.start()
        socket_server = await websockets.serve(
            lambda ws: voice.serve_client(ws, Model(), segmenter=voice.AudioSegmenter(silence_ms=40)),
            "127.0.0.1", 0,
        )
        try:
            address = f"ws://127.0.0.1:{socket_server.sockets[0].getsockname()[1]}"
            async with websockets.connect(address) as ws:
                self.assertEqual(json.loads(await ws.recv())["type"], "hello")

                async def pcm():
                    for index in range(14):
                        await ws.send(b"\x00\x10\x00\x00" * 160 if index < 4 else bytes(640))
                        if index in (1, 5, 10):
                            await ws.send(json.dumps({"type": "ping", "id": index}))
                        await asyncio.sleep(0.02)

                def post(sequence):
                    client = http.client.HTTPConnection("127.0.0.1", qr_server.server_port, timeout=2)
                    try:
                        client.request("POST", "/qr", b"protocol-test-jpeg", {
                            "Content-Type": "image/jpeg", "X-Frame-Sequence": str(sequence),
                        })
                        reply = client.getresponse()
                        self.assertEqual(reply.status, 200)
                        result = json.loads(reply.read())
                        self.assertEqual((result["id"], result["sequence"]), ("PCB-01", sequence))
                    finally:
                        client.close()

                async def images():
                    for sequence in range(6):
                        await asyncio.to_thread(post, sequence)
                        await asyncio.sleep(0.04)

                async def replies():
                    pongs, subtitle = set(), False
                    while len(pongs) < 3 or not subtitle:
                        value = json.loads(await asyncio.wait_for(ws.recv(), timeout=2))
                        if value["type"] == "pong": pongs.add(value["id"])
                        if value["type"] == "transcript":
                            self.assertEqual(value["text"], "你好小车")
                            subtitle = True

                await asyncio.wait_for(asyncio.gather(pcm(), images(), replies()), timeout=5)
        finally:
            socket_server.close()
            await socket_server.wait_closed()
            await asyncio.to_thread(qr_server.shutdown)
            qr_server.server_close()
            thread.join(timeout=2)


if __name__ == "__main__":
    unittest.main()
