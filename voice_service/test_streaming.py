"""M07 tests use synthetic PCM and a local imitation of the speech server."""

import asyncio
import json
import unittest
from unittest.mock import Mock, patch

import numpy as np
import websockets

from streaming import SpeechGate, StreamSession, filter_pcm
from open_asr import XiaoZhi
from service import serve_client


FRAME = bytes(640)
VOICE = b"\x40\x00\xc0\xff" * 160


class GateTests(unittest.TestCase):
    def test_low_noise_rejected_even_when_vad_score_is_high(self):
        gate = SpeechGate(lambda _: 0.66)
        for i in range(50):
            self.assertIsNone(gate.push(b"\x1b\x00\xe5\xff" * 160, i * 20))

    def test_hum_reduced_and_voice_band_retained(self):
        def amplitude(hz):
            raw = (200 + 100 * np.sin(2 * np.pi * hz * np.arange(1600) / 16000))
            pcm = filter_pcm(raw.astype("<i2").tobytes())
            return np.std(np.frombuffer(pcm, dtype="<i2")[60:-60])

        self.assertLess(amplitude(60), 150)
        self.assertGreater(amplitude(800), 480)
        self.assertEqual(filter_pcm(FRAME * 5), FRAME * 5)

    def test_noise_does_not_start_stream_and_early_frames_are_retained(self):
        gate = SpeechGate(lambda _: 0.1)
        for i in range(100):
            self.assertIsNone(gate.push(FRAME, i * 20))
        gate.score = lambda _: 0.8
        for i in range(5):
            chunk = gate.push(VOICE, 2000 + i * 20)
        self.assertEqual(chunk.start, 1700)
        self.assertEqual(len(chunk.pcm), 20 * 640)
        self.assertFalse(chunk.final)
        gate.score = lambda _: 0
        for i in range(20):
            chunk = gate.push(FRAME, 2100 + i * 20)
            if chunk:
                self.assertEqual(chunk.final, i == 19)
        self.assertTrue(chunk.complete)
        self.assertEqual(chunk.end, 2480)

    def test_long_speech_and_continuation_cannot_drive(self):
        gate = SpeechGate(lambda _: 1)
        chunks = [gate.push(VOICE, i * 20) for i in range(410)]
        self.assertEqual(sum(len(c.pcm) for c in chunks[:400] if c), 400 * 640)
        self.assertTrue(chunks[399].final)
        self.assertFalse(chunks[399].complete)
        gate.score = lambda _: 0
        for i in range(20):
            end = gate.push(FRAME, 8200 + i * 20)
        self.assertTrue(end.final)
        self.assertFalse(end.complete)


class StreamingTests(unittest.IsolatedAsyncioTestCase):
    async def test_subtitles_only_even_for_complete_command(self):
        class Recognizer:
            async def recognize(self, frames, partial):
                while await frames.get() is not None:
                    pass
                return "小车前进"

        score = Mock(side_effect=[0.9, 0, 0, 0, 0])
        stream = StreamSession(Recognizer(), score)
        async with websockets.serve(
            lambda ws: serve_client(ws, None, stream=stream, subtitles_only=True),
            "127.0.0.1", 0
        ) as server:
            url = f"ws://127.0.0.1:{server.sockets[0].getsockname()[1]}"
            async with websockets.connect(url) as car:
                self.assertEqual(json.loads(await car.recv())["voice_drive"], 0)
                for i in range(40):
                    await car.send((20 * i).to_bytes(4, "little") + VOICE)
                result = json.loads(await asyncio.wait_for(car.recv(), 2))
                self.assertEqual(result["text"], "小车前进")
                self.assertNotIn("drive", result)

    async def test_xiaozhi_handshake_pcm_and_result(self):
        async def local_server(ws):
            hello = json.loads(await ws.recv())
            self.assertEqual(hello["audio_params"]["format"], "pcm")
            await ws.send(json.dumps(dict(hello, session_id="test")))
            self.assertEqual(json.loads(await ws.recv())["state"], "start")
            self.assertEqual(await ws.recv(), FRAME * 3)
            self.assertEqual(await ws.recv(), FRAME * 3)
            self.assertEqual(json.loads(await ws.recv())["state"], "stop")
            for kind, session in (("llm", "test"), ("stt", "other"), ("stt", "test")):
                text = "小车前进吗" if (kind, session) == ("stt", "test") else "小车前进"
                await ws.send(json.dumps({"type": kind, "session_id": session, "text": text}))

        async with websockets.serve(local_server, "127.0.0.1", 0) as server:
            api = XiaoZhi()
            api.endpoint = f"ws://127.0.0.1:{server.sockets[0].getsockname()[1]}"
            frames = asyncio.Queue()
            frames.put_nowait(FRAME * 5)
            frames.put_nowait(None)
            with patch.dict("os.environ", {"XIAOZHI_LOCAL_TOKEN": ""}):
                result = await asyncio.wait_for(api.recognize(frames, Mock()), 2)
            self.assertEqual(result, "小车前进吗")

    async def test_failed_recognition_disconnects_without_drive(self):
        class Failing:
            async def recognize(self, frames, partial):
                raise OSError("backend failed")

        stream = StreamSession(Failing(), lambda _: 0.9)
        async with websockets.serve(
            lambda ws: serve_client(ws, None, stream=stream), "127.0.0.1", 0
        ) as server:
            url = f"ws://127.0.0.1:{server.sockets[0].getsockname()[1]}"
            async with websockets.connect(url) as car:
                await car.recv()
                with self.assertLogs("cybertrack.voice", level="ERROR"):
                    for i in range(20):
                        await car.send((20 * i).to_bytes(4, "little") + VOICE)
                    with self.assertRaises(websockets.ConnectionClosed):
                        await asyncio.wait_for(car.recv(), 2)
                self.assertEqual(car.close_code, 1011)

    async def test_car_heartbeat_partial_final_and_comparison(self):
        class Recognizer:
            async def recognize(self, frames, partial):
                await frames.get()
                partial("小车前进")
                while await frames.get() is not None:
                    pass
                return "小车前进两秒"

        comparison = Mock()
        stream = StreamSession(Recognizer(), lambda _: 0.9)
        async with websockets.serve(
            lambda ws: serve_client(ws, None, comparison=comparison, stream=stream),
            "127.0.0.1", 0
        ) as server:
            url = f"ws://127.0.0.1:{server.sockets[0].getsockname()[1]}"
            async with websockets.connect(url) as car:
                await car.recv()
                for i in range(20):
                    await car.send((20 * i).to_bytes(4, "little") + VOICE)
                preview = json.loads(await asyncio.wait_for(car.recv(), 2))
                self.assertEqual(preview["id"], 0)
                self.assertNotIn("drive", preview)
                comparison.submit.assert_not_called()
                await car.send('{"type":"ping","id":1}')
                self.assertEqual(json.loads(await car.recv())["type"], "pong")
                stream.gate.score = lambda _: 0
                for i in range(20, 40):
                    await car.send((20 * i).to_bytes(4, "little") + FRAME)
                final = json.loads(await asyncio.wait_for(car.recv(), 2))
                self.assertEqual(final["drive"], {"action": "F", "ms": 2000, "start": 0, "end": 780})
                comparison.submit.assert_called_once()
