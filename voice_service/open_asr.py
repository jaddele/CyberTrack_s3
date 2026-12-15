"""M07: local streaming Paraformer or a self-hosted XiaoZhi PCM server."""

import asyncio
import json
import os
import threading

import numpy as np
import websockets

from protocol import SAMPLE_RATE


def checked_text(first, second):
    """A second decode can veto motion or complete a subtitle, never add motion."""
    from smart_drive import candidate, quick_stop
    before, after = candidate(first), candidate(second)
    if quick_stop(first):
        return first
    if quick_stop(second):
        return second
    if before != after:
        if before and not after and second.startswith(first):
            return second
        return "口令不确定，请重说"
    if not before and second.startswith(first):
        return second
    return first


class Paraformer:
    def __init__(self, review=False):
        import sherpa_onnx
        from setup_m07 import verified_models

        files = verified_models()
        self.model = sherpa_onnx.OnlineRecognizer.from_paraformer(
            tokens=str(files["tokens.txt"]),
            encoder=str(files["encoder.int8.onnx"]),
            decoder=str(files["decoder.int8.onnx"]),
            sample_rate=SAMPLE_RATE, num_threads=2, provider="cpu",
        )
        self.lock = threading.Lock()
        self.review = review

    def _decode(self, stream, pcm):
        with self.lock:
            if pcm is None:
                # Flush the last acoustic context without waiting in real time.
                stream.accept_waveform(SAMPLE_RATE, np.zeros(8000, dtype=np.float32))
                stream.input_finished()
            else:
                samples = np.frombuffer(pcm, dtype="<i2").astype(np.float32) / 32768.0
                stream.accept_waveform(SAMPLE_RATE, samples)
            while self.model.is_ready(stream):
                self.model.decode_stream(stream)
            return self.model.get_result(stream).strip()

    async def recognize(self, frames, partial):
        stream = self.model.create_stream()
        previous = ""
        utterance = bytearray()
        while True:
            pcm = await frames.get()
            text = await asyncio.to_thread(self._decode, stream, pcm)
            if pcm is None:
                if self.review and "".join(text.split()).replace("車", "车").startswith("小车"):
                    from smart_drive import quick_stop
                    if not quick_stop(text):
                        # Shift model chunk boundaries by 300 ms, with no wall-clock wait.
                        padded = bytes(9600) + utterance
                        other = await asyncio.to_thread(self.short_window, padded)
                        return checked_text(text, other)
                return text
            if self.review:  # SpeechGate caps this copy at eight seconds.
                utterance.extend(pcm)
            if text and text != previous:
                partial(text)
                previous = text

    def short_window(self, pcm):
        """Finalize a separate short window without changing the subtitle stream."""
        stream = self.model.create_stream()
        self._decode(stream, pcm)
        return self._decode(stream, None)


class XiaoZhi:
    """Bridge to the PCM-capable xinnan-tech server on this PC, not a public demo."""

    endpoint = "ws://127.0.0.1:8000/xiaozhi/v1/"

    async def recognize(self, frames, partial):
        headers = {"Device-Id": "02:00:00:00:07:01", "Client-Id": "cybertrack-m07",
                   "Protocol-Version": "1"}
        token = os.environ.get("XIAOZHI_LOCAL_TOKEN")
        if token:
            headers["Authorization"] = "Bearer " + token
        async with LocalConnection(self.endpoint, additional_headers=headers, open_timeout=2,
                                   close_timeout=0.2, max_queue=8) as ws:
            await ws.send(json.dumps({
                "type": "hello", "version": 1, "transport": "websocket",
                "audio_params": {"format": "pcm", "sample_rate": SAMPLE_RATE,
                                 "channels": 1, "frame_duration": 60},
            }))
            hello = json.loads(await asyncio.wait_for(ws.recv(), 2))
            if hello.get("type") != "hello" or hello.get("audio_params", {}).get("format") != "pcm":
                raise RuntimeError("Server must support PCM input")
            session = hello["session_id"]
            listen = {"type": "listen", "session_id": session, "mode": "manual"}
            await ws.send(json.dumps(dict(listen, state="start")))
            buffer = bytearray()
            while (pcm := await frames.get()) is not None:
                buffer.extend(pcm)
                while len(buffer) >= 1920:
                    await ws.send(bytes(buffer[:1920]))
                    del buffer[:1920]
            if buffer:
                await ws.send(bytes(buffer).ljust(1920, b"\0"))
            await ws.send(json.dumps(dict(listen, state="stop")))
            async for message in ws:
                if isinstance(message, str):
                    data = json.loads(message)
                    if data.get("type") == "stt" and data.get("session_id") == session:
                        return data.get("text", "").strip()
            raise RuntimeError("Missing XiaoZhi transcript")


class LocalConnection(websockets.connect):
    def process_redirect(self, exc):
        return exc  # No redirects with audio or authentication headers.
