"""In-process WebSocket integration tests for the car voice protocol."""

import asyncio
import json
import sys
import tempfile
import threading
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
from drive import parse_drive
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


class DriveGrammarTests(unittest.TestCase):
    def test_complete_phrases(self):
        for phrase, action, ms in [
            ("小车，前进两秒。", "F", 2000), ("小車後退 ３ 秒！", "B", 3000),
            ("小车向左转", "L", 1000), ("小车右转一秒", "R", 1000),
            ("停车", "S", 0), ("小车，停下来", "S", 0),
        ]:
            self.assertEqual(parse_drive(phrase), {"action": action, "ms": ms})
        for phrase in ("你好，Jared，我是你的小智", "前进", "小车不要前进", "小车前进吗",
                       "小车前进？", "小车前进然后右转", "小车左转4秒", "小车前进0秒",
                       "我说小车后退", "小车前进1.5秒", "小车前进十秒"):
            self.assertIsNone(parse_drive(phrase), phrase)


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
        for _ in range(32):  # Allow for uneven frame arrival.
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

    async def test_device_clock_survives_recognition(self):
        with patch.object(service, "transcribe_utterance", return_value="小车，前进两秒。"):
            for i in range(40):
                frame = b"\x00\x10\x00\x00" * 160 if i < 4 else bytes(640)
                await self.websocket.send((2000 + i * 20).to_bytes(4, "little") + frame)
                await asyncio.sleep(0.02)
            reply = json.loads(await asyncio.wait_for(self.websocket.recv(), timeout=2))
        self.assertEqual(reply["id"], 1)
        self.assertEqual(reply["drive"]["start"], 2000)
        self.assertGreater(reply["drive"]["end"], 2080)
        self.assertEqual(reply["drive"]["action"], "F")
        self.assertEqual(reply["drive"]["ms"], 2000)

    async def test_command_uses_actual_pre_roll_stamp_across_wrap_and_frame_loss(self):
        with patch.object(service, "transcribe_utterance", return_value="小车前进"):
            for i in range(12):
                stamp = (2**32 - 200 + i * 20) % 2**32
                await self.websocket.send(stamp.to_bytes(4, "little") + bytes(640))
            for i in range(36):
                frame = b"\x00\x10\x00\x00" * 160 if i < 3 else bytes(640)
                await self.websocket.send((100 + i * 20).to_bytes(4, "little") + frame)
                await asyncio.sleep(0.02)
            reply = json.loads(await asyncio.wait_for(self.websocket.recv(), timeout=2))
        self.assertEqual(reply["drive"]["start"], 2**32 - 160)
        self.assertGreater(reply["drive"]["end"], 100)

    async def test_legacy_frames_are_subtitles_only(self):
        with patch.object(service, "transcribe_utterance", return_value="小车前进"):
            await self.send_speech_and_silence()
            reply = json.loads(await asyncio.wait_for(self.websocket.recv(), timeout=2))
        self.assertNotIn("drive", reply)

    async def test_newer_stop_prevents_queued_start(self):
        import threading
        release = threading.Event()

        def delayed(_model, _pcm):
            release.wait(4)
            return "小车前进"

        with patch.object(service, "transcribe_utterance", side_effect=delayed) as recognize:
            for base in (1000, 2000):
                for i in range(37):
                    frame = b"\x00\x10\x00\x00" * 160 if i < 3 else bytes(640)
                    await self.websocket.send((base + i * 20).to_bytes(4, "little") + frame)
                    await asyncio.sleep(0.02)
            await self.websocket.send('{"type":"ping","id":3}')
            self.assertEqual(json.loads(await self.websocket.recv())["type"], "pong")
            recognize.side_effect = lambda *_: "停车"
            release.set()
            first = json.loads(await asyncio.wait_for(self.websocket.recv(), timeout=2))
            second = json.loads(await asyncio.wait_for(self.websocket.recv(), timeout=2))
        self.assertNotIn("drive", first)
        self.assertEqual(second["drive"]["action"], "S")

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
        # Hold the consumer until overflow is observed. A fixed sleep races
        # against the sender on a busy Windows host.
        release = threading.Event()

        class BlockedModel(StubModel):
            def transcribe(self, *args, **kwargs):
                if not release.wait(12):
                    raise RuntimeError("Test consumer did not get released")
                return super().transcribe(*args, **kwargs)

        self.model = BlockedModel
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
        try:
            async with asyncio.timeout(10):
                for _ in range(51 * 4):
                    await self.websocket.send(speech)
                message = json.loads(await self.websocket.recv())
                self.assertEqual(message["type"], "error")
                self.assertIn("丢弃", message["message"])
        finally:
            release.set()


if __name__ == "__main__":
    unittest.main()
