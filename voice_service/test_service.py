"""In-process WebSocket integration tests for the car voice protocol."""

import asyncio
import sys
import tempfile
import types
import unittest
from unittest.mock import patch
from pathlib import Path

import websockets

SERVICE_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(SERVICE_DIR))

# The tests exercise the WebSocket/session code without downloading Whisper.
if "faster_whisper" not in sys.modules:
    fake_whisper = types.ModuleType("faster_whisper")
    fake_whisper.WhisperModel = object
    sys.modules["faster_whisper"] = fake_whisper

import service  # noqa: E402
from capture import RawPcmCapture  # noqa: E402
from protocol import AudioSegmenter  # noqa: E402


class StubModel:
    def __init__(self, delay=0.0):
        self.delay = delay

    def transcribe(self, _wav_file, **_options):
        import time

        if self.delay:
            time.sleep(self.delay)
        return iter([types.SimpleNamespace(text="你好，Jared")]), None


class VoiceServiceIntegrationTests(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.connection_closed = asyncio.Event()
        self.server = await websockets.serve(self.handle_client, "127.0.0.1", 0)
        self.port = self.server.sockets[0].getsockname()[1]
        self.websocket = await websockets.connect(
            f"ws://127.0.0.1:{self.port}", open_timeout=2
        )
        hello = await asyncio.wait_for(self.websocket.recv(), timeout=1)
        self.assertIn('"type": "hello"', hello)

    async def asyncTearDown(self):
        await self.websocket.close()
        self.server.close()
        await self.server.wait_closed()

    def model(self):
        return StubModel()

    async def handle_client(self, websocket, segmenter=None):
        try:
            await service.serve_client(websocket, self.model(), segmenter=segmenter)
        finally:
            self.connection_closed.set()

    async def send_speech_and_silence(self):
        speech = b"\x00\x10\x00\x00" * 160
        silence = bytes(640)
        for _ in range(5):
            await self.websocket.send(speech)
            await asyncio.sleep(0.02)
        for _ in range(32):  # Cross 600 ms even if the first frame lands late.
            await self.websocket.send(silence)
            await asyncio.sleep(0.02)

    async def test_silence_creates_no_transcript_and_heartbeat_works(self):
        for _ in range(40):
            await self.websocket.send(bytes(640))
        await self.websocket.send('{"type":"ping","id":7}')
        pong = await asyncio.wait_for(self.websocket.recv(), timeout=1)
        self.assertIn('"type": "pong"', pong)
        self.assertIn('7', pong)
        with self.assertRaises(asyncio.TimeoutError):
            await asyncio.wait_for(self.websocket.recv(), timeout=0.1)

    async def test_disconnect_closes_session_tasks(self):
        await self.websocket.close()
        await asyncio.wait_for(self.connection_closed.wait(), timeout=1)

    async def test_recognition_exception_reports_critical_error(self):
        # A responding heartbeat must not disguise a broken recognizer on the car.
        with patch.object(service, "transcribe_utterance", side_effect=RuntimeError("model failed")):
            with self.assertLogs("cybertrack.voice", level="ERROR"):
                await self.send_speech_and_silence()
                message = await asyncio.wait_for(self.websocket.recv(), timeout=2)
        import json
        self.assertEqual(json.loads(message)["type"], "error")
        self.assertTrue(json.loads(message)["fatal"])
        await self.websocket.send('{"type":"ping","id":99}')
        self.assertEqual(json.loads(await self.websocket.recv())["type"], "pong")

    async def test_heartbeat_accepts_device_diagnostics(self):
        await self.websocket.send('{"type":"ping","id":12,"diag":{"loop_ms":100,"mic":20,"display":4,"phase":7}}')
        pong = await asyncio.wait_for(self.websocket.recv(), timeout=1)
        self.assertIn('"type": "pong"', pong)
        self.assertIn('12', pong)

    async def test_manual_record_command_captures_audio_from_car_session(self):
        temporary = tempfile.TemporaryDirectory()
        capture = RawPcmCapture(Path(temporary.name))
        await self.websocket.close()
        self.server.close()
        await self.server.wait_closed()
        self.connection_closed = asyncio.Event()
        self.server = await websockets.serve(
            lambda websocket: service.serve_client(
                websocket, self.model(), capture=capture
            ),
            "127.0.0.1",
            0,
        )
        self.port = self.server.sockets[0].getsockname()[1]

        car = await websockets.connect(f"ws://127.0.0.1:{self.port}")
        controller = await websockets.connect(f"ws://127.0.0.1:{self.port}")
        try:
            await car.recv()
            await controller.recv()
            await controller.send('{"type":"record","seconds":1}')
            started = await asyncio.wait_for(controller.recv(), timeout=1)
            self.assertIn('"status": "started"', started)

            frame = b"".join(
                (5000 if index % 16 < 8 else 1000).to_bytes(
                    2, "little", signed=True
                )
                for index in range(320)
            )
            for _ in range(50):
                await car.send(frame)

            completed = await asyncio.wait_for(controller.recv(), timeout=3)
            self.assertIn('"status": "complete"', completed)
            self.assertTrue(capture.last_result["file"])
            self.assertEqual(capture.last_result["frames"], 50)
        finally:
            await car.close()
            await controller.close()
            temporary.cleanup()

    async def test_pcm_returns_chinese_text(self):
        await self.send_speech_and_silence()
        while True:
            message = await asyncio.wait_for(self.websocket.recv(), timeout=2)
            if '"type": "transcript"' in message:
                self.assertIn("你好，Jared", message)
                return

    async def test_slow_recognition_does_not_block_heartbeat(self):
        await self.websocket.close()
        self.server.close()
        await self.server.wait_closed()
        self.model = lambda: StubModel(delay=1.2)
        self.connection_closed = asyncio.Event()
        self.server = await websockets.serve(self.handle_client, "127.0.0.1", 0)
        self.port = self.server.sockets[0].getsockname()[1]
        self.websocket = await websockets.connect(f"ws://127.0.0.1:{self.port}")
        await self.websocket.recv()
        await self.send_speech_and_silence()
        await self.websocket.send('{"type":"ping","id":8}')
        pong = await asyncio.wait_for(self.websocket.recv(), timeout=0.4)
        self.assertIn('"type": "pong"', pong)
        transcript = await asyncio.wait_for(self.websocket.recv(), timeout=2)
        self.assertIn('"type": "transcript"', transcript)

    async def test_full_recognition_queue_reports_dropped_audio(self):
        self.model = lambda: StubModel(delay=2.0)
        await self.websocket.close()
        self.server.close()
        await self.server.wait_closed()
        self.connection_closed = asyncio.Event()
        self.server = await websockets.serve(
            lambda websocket: self.handle_client(
                websocket, segmenter=AudioSegmenter(max_seconds=1)
            ),
            "127.0.0.1",
            0,
        )
        self.port = self.server.sockets[0].getsockname()[1]
        self.websocket = await websockets.connect(f"ws://127.0.0.1:{self.port}")
        await self.websocket.recv()

        speech = b"\x00\x10\x00\x00" * 160
        deadline = asyncio.get_running_loop().time() + 10
        for _ in range(51 * 4):
            remaining = deadline - asyncio.get_running_loop().time()
            await asyncio.wait_for(self.websocket.send(speech), timeout=remaining)

        while True:
            remaining = deadline - asyncio.get_running_loop().time()
            message = await asyncio.wait_for(self.websocket.recv(), timeout=remaining)
            if '"type": "error"' in message:
                self.assertIn("丢弃", message)
                return


if __name__ == "__main__":
    unittest.main()
