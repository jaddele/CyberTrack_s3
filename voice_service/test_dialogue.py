"""Loopback M09 with deterministic ASR, model and synthesizer. No real motors."""
import asyncio
import json
import struct
import threading
import unittest
from unittest.mock import patch
from urllib.error import HTTPError

import httpx

import websockets

from dialogue import Dialogue, addressed, answer, packets, MAX_BYTES
from deepseek_reply import stream_text
from open_asr import checked_text
from drive import parse_drive
from smart_drive import candidate
from service import serve_client
from smart_drive import DeepSeekDrive
from test_smart_drive import FakeStream


class DialogueRules(unittest.TestCase):
    def test_review_can_veto_but_cannot_create_motion(self):
        for first, second in (("小车前进", "小车前进吗"), ("小车左转", "小车右转"),
                              ("小车前进", ""), ("小车前进三", "小车前进三秒"),
                              ("小车不要前进", "小车前进"), ("小车前进", "小车前进两秒")):
            checked = checked_text(first, second)
            self.assertIsNone(parse_drive(checked))
            self.assertIsNone(candidate(checked))
        self.assertEqual(checked_text("小车你叫什么名", "小车你叫什么名字"), "小车你叫什么名字")
        self.assertEqual(checked_text("小车前进", "小车前进"), "小车前进")
        self.assertEqual(checked_text("停车", "小车前进"), "停车")

    def test_only_short_addressed_questions(self):
        for text in ("小车你叫什么名字", "小車，为什么天空是蓝色的？"):
            self.assertTrue(addressed(text))
        for text in ("今天几点", "朋友说小车你好", "小车", "小车" + "啊" * 80,
                     "小车不要前进", "小车往左转五秒", "小车往右拐一下", "停车"):
            self.assertFalse(addressed(text))

    def test_reject_extra_control_fields(self):
        with patch("dialogue._request", return_value={"answer": "你好", "drive": {"action": "F"}}):
            with self.assertRaises(ValueError):
                answer("dummy", [], "小车你好")

    def test_packets(self):
        pcm = bytes(MAX_BYTES)
        data = list(packets(3, pcm))
        self.assertEqual(b"".join(chunk[12:] for chunk in data), pcm)
        for index, chunk in enumerate(data):
            self.assertEqual(struct.unpack("<III", chunk[:12]), (3, index * 2048, len(pcm)))
            self.assertLessEqual(len(chunk), 2060)
        for bad in (b"", bytes(1), pcm + bytes(2)):
            with self.assertRaises(ValueError):
                list(packets(1, bad))


class DialogueSession(unittest.IsolatedAsyncioTestCase):
    async def asyncSetUp(self):
        self.stream = FakeStream()
        self.chat = Dialogue("dummy", b"OK")
        self.server = await websockets.serve(
            lambda ws: serve_client(ws, None, stream=self.stream, smart=DeepSeekDrive("dummy"),
                                    dialogue=self.chat), "127.0.0.1", 0)
        self.car = await websockets.connect(f"ws://127.0.0.1:{self.server.sockets[0].getsockname()[1]}")
        self.assertEqual((await self.receive())["voice_drive"], 1)
        self.model = self.enterContext(patch("dialogue.answer", return_value="小车前进三秒"))
        self.tts = self.enterContext(patch("dialogue.synthesize", return_value=bytes(2080)))

    async def asyncTearDown(self):
        await self.car.close()
        self.server.close()
        await self.server.wait_closed()

    async def receive(self):
        data = await asyncio.wait_for(self.car.recv(), 2)
        return data if isinstance(data, bytes) else json.loads(data)

    async def ping(self, done=0):
        await self.car.send(json.dumps({"type": "ping", "id": 2, "reply_pcm": 1, "done": done}))
        self.assertEqual((await self.receive())["type"], "pong")

    async def say(self, text, stamp=3000):
        await self.stream.commands.put((text, stamp))
        return await self.receive()

    async def quiet(self):
        with self.assertRaises(asyncio.TimeoutError):
            await asyncio.wait_for(self.car.recv(), 0.08)

    async def test_only_speak_when_car_accepts_pcm_and_text_is_complete(self):
        await self.say("小车你好")  # M06 hasn't announced support
        await self.ping()
        for text, stamp in (("小车你好", None), ("小车不要前进", 42), ("你好", 43)):
            self.assertNotIn("drive", await self.say(text, stamp))
        await self.quiet()
        self.model.assert_not_called()
        self.tts.assert_not_called()

    async def test_multiturn_model_text_never_becomes_drive(self):
        await self.ping()
        for i in range(3):
            first = await self.say("小车你好")
            self.assertNotIn("drive", first)
            self.assertIn("思考中", (await self.receive())["text"])
            result = await self.receive()
            self.assertNotIn("drive", result)
            self.assertEqual(result["text"], "小智：小车前进三秒")
            for packet in packets(first["id"], bytes(2080)):
                self.assertEqual(await self.receive(), packet)
            self.assertEqual(len(self.model.call_args.args[1]), i)
        self.assertEqual(len(self.chat.history), 2)

    async def test_stationary_mode_disables_standard_and_cloud_motion(self):
        await self.car.send(json.dumps({"type": "ping", "id": 1, "reply_pcm": 1, "chat_only": True}))
        self.assertEqual((await self.receive())["type"], "pong")
        await self.ping()  # the stationary flag is latched until disconnect
        for text in ("小车前进", "小车往前挪一点", "停车"):
            self.assertNotIn("drive", await self.say(text))
        await self.quiet()
        self.model.assert_not_called()
        await self.say("小车你好")
        self.assertIn("思考中", (await self.receive())["text"])
        self.assertNotIn("drive", await self.receive())
        self.assertIsInstance(await self.receive(), bytes)

    async def test_only_confirm_after_matching_timed_finish(self):
        await self.ping()
        move = await self.say("小车前进一秒")
        self.assertEqual(move["drive"]["action"], "F")
        await self.ping(move["id"] + 1)
        await self.quiet()
        await self.ping(move["id"])
        self.assertEqual(await self.receive(), next(packets(move["id"], b"OK")))
        await self.ping(move["id"])
        await self.quiet()
        self.model.assert_not_called()

    async def test_heartbeat_and_stop_interrupt_delayed_answer(self):
        hold = threading.Event()
        self.model.side_effect = lambda *args: hold.wait(3) and "迟到的回答"
        try:
            await self.ping()
            await self.say("小车你好")
            await self.receive()
            await self.ping()
            self.assertEqual((await self.say("停车"))["drive"]["action"], "S")
        finally:
            hold.set()
        await self.quiet()
        self.tts.assert_not_called()

    async def test_failure_keeps_local_control(self):
        await self.ping()
        self.model.side_effect = OSError("offline")
        await self.say("小车你好")
        await self.receive()
        self.assertIn("不可用", (await self.receive())["text"])
        self.assertEqual((await self.say("小车左转"))["drive"]["action"], "L")
        self.assertEqual((await self.say("停车"))["drive"]["action"], "S")
        self.model.side_effect = None
        self.tts.side_effect = ValueError()
        await self.say("小车讲个笑话")
        await self.receive()
        await self.receive()
        self.assertIn("播报失败", (await self.receive())["text"])
        await self.ping()

    async def test_stream_plays_first_sentence_early_and_waits_for_matching_ack(self):
        self.chat.stream_reply = True
        resume = asyncio.Event()

        async def model(*_args):
            yield "第一句"
            yield "。第二"
            await resume.wait()
            yield "句。"

        with patch("deepseek_reply.stream_text", model):
            await self.ping()
            first = await self.say("小车讲个笑话")
            self.assertIn("思考中", (await self.receive())["text"])
            self.assertEqual((await self.receive())["text"], "小智：第一句。")
            first_id = first["id"]
            for packet in packets(first_id, bytes(2080)):
                self.assertEqual(await self.receive(), packet)
            await self.quiet()
            resume.set()
            await self.car.send(json.dumps({"type": "ping", "reply_pcm": 1, "played": first_id + 1}))
            self.assertEqual((await self.receive())["type"], "pong")
            await self.quiet()
            await self.car.send(json.dumps({"type": "ping", "reply_pcm": 1, "played": first_id}))
            self.assertEqual((await self.receive())["type"], "pong")
            caption = await self.receive()
            self.assertEqual(caption["text"], "小智：第一句。第二句。")
            self.assertGreater(caption["id"], first_id)
            self.assertNotIn("drive", caption)
            for packet in packets(caption["id"], bytes(2080)):
                self.assertEqual(await self.receive(), packet)

    async def test_stop_cancels_stream_during_playback_ack_wait(self):
        self.chat.stream_reply = True

        async def model(*_args):
            yield "第一句。第二句。"

        with patch("deepseek_reply.stream_text", model):
            await self.ping()
            first = await self.say("小车讲个笑话")
            await self.receive()  # thinking
            await self.receive()  # first part caption
            for packet in packets(first["id"], bytes(2080)):
                self.assertEqual(await self.receive(), packet)
            self.assertEqual((await self.say("停车"))["drive"]["action"], "S")
            await self.car.send(json.dumps({"type": "ping", "reply_pcm": 1, "played": first["id"]}))
            self.assertEqual((await self.receive())["type"], "pong")
            await self.quiet()
            self.assertFalse(self.chat.history)

    async def test_insufficient_balance_is_visible_and_local_stop_still_works(self):
        self.model.side_effect = HTTPError("https://api.deepseek.com", 402, "", None, None)
        await self.ping()
        await self.say("小车你好")
        await self.receive()  # thinking
        self.assertEqual((await self.receive())["text"], "DeepSeek 余额不足")
        self.assertEqual((await self.say("停车"))["drive"]["action"], "S")


class DeepSeekStreamTest(unittest.IsolatedAsyncioTestCase):
    async def test_stream_requires_successful_termination(self):
        client_class = httpx.AsyncClient
        chunk = 'data: {"choices":[{"delta":{"content":"你好"},"finish_reason":null}]}\n\n'
        end = 'data: {"choices":[{"delta":{},"finish_reason":"stop"}]}\n\ndata: [DONE]\n\n'
        for tail in (end, "data: [DONE]\n\n", ""):
            def respond(request):
                self.assertTrue(json.loads(request.content)["stream"])
                self.assertEqual(request.url.host, "api.deepseek.com")
                return httpx.Response(200, text=chunk + tail,
                                      headers={"Content-Type": "text/event-stream"})

            def mock_client(**kwargs):
                return client_class(transport=httpx.MockTransport(respond), **kwargs)

            with patch("deepseek_reply.httpx.AsyncClient", mock_client):
                if tail == end:
                    self.assertEqual([data async for data in stream_text("test", "test", "dummy")], ["你好"])
                else:
                    with self.assertRaises(ValueError):
                        [data async for data in stream_text("test", "test", "dummy")]
