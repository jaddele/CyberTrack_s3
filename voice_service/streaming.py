"""M07 speech detection and bounded streaming, independent of the ASR vendor."""

import asyncio
from collections import deque
from dataclasses import dataclass

import numpy as np

from audio_processing import prepare_pcm_for_recognition
from protocol import AudioSegmenter, FRAME_BYTES


def filter_pcm(raw):
    """Keep the original recording. Remove low rumble from the 8x ASR copy."""
    samples = np.frombuffer(prepare_pcm_for_recognition(raw), dtype="<i2")
    # Subtract an 81-sample (~5 ms) moving average, centred on each sample.
    low = np.convolve(np.pad(samples, 40, mode="reflect"), np.ones(81) / 81, mode="valid")
    return np.clip(samples - low, -32768, 32767).astype("<i2").tobytes()


def load_speech_score():
    # Import only in M07. This small VAD ships with faster-whisper.
    from faster_whisper.vad import get_vad_model
    model = get_vad_model()

    def score(pcm):
        # Silero takes 512-sample blocks. 320 ms = 10 blocks of context.
        samples = np.frombuffer(pcm[-16 * FRAME_BYTES:], dtype="<i2").astype(np.float32)
        confidence = model(samples / 32768.0)
        return float(confidence[-3:].max())

    return score


@dataclass
class Chunk:
    pcm: bytes
    start: int | None
    end: int | None
    final: bool
    complete: bool


class SpeechGate:
    """Check speech every 100 ms. Keep a 400 ms window for quiet syllables."""

    def __init__(self, score):
        self.score = score
        self.history = deque(maxlen=20)
        self.pending = 0
        self.active_frames = 0
        self.silence = 0
        self.split = False
        self.start = None

    def push(self, frame, stamp):
        self.history.append((frame, stamp))
        self.pending += 1
        if self.pending < 5:
            return None
        self.pending = 0
        if len(self.history) < 20:
            return None

        window = filter_pcm(b"".join(data for data, _ in self.history))
        probability = self.score(window)
        if self.active_frames == 0 and not self.split:
            # A quiet M06 capture scored 0.66 but never exceeded 27 AC RMS.
            # Verify energy too, using raw samples before digital gain.
            if probability < 0.5 or max(AudioSegmenter.rms(data) for data, _ in self.history) < 32:
                return None
            self.start = self.history[0][1]
            count = 20
        else:
            count = 5
        self.active_frames += count
        self.silence = self.silence + 1 if probability < 0.30 else 0
        paused = self.silence >= 4
        full = self.active_frames >= 400  # 8 seconds, including pre-roll.
        chunk = Chunk(window[-count * FRAME_BYTES:], self.start, stamp,
                      paused or full, paused and not full and not self.split)
        if chunk.final:
            self.active_frames = 0
            self.split = not paused
            self.start = None
            if paused:
                self.history.clear()
                self.silence = 0
        return chunk


class StreamSession:
    """One car connection. No session, labels or audio survive reconnect."""

    def __init__(self, backend, score):
        self.backend = backend
        self.gate = SpeechGate(score)
        self.incoming = asyncio.Queue(maxsize=50)
        self.number = 0

    async def run(self, outgoing, publish):
        jobs = set()
        frames = None
        async with asyncio.TaskGroup() as group:
            while True:
                frame, stamp = await self.incoming.get()
                # Keep VAD and filtering off the heartbeat event loop.
                chunk = await asyncio.to_thread(self.gate.push, frame, stamp)
                if chunk is None:
                    continue
                if frames is None:
                    if len(jobs) >= 2:
                        raise RuntimeError("ASR backlog")
                    frames = asyncio.Queue(maxsize=20)
                    finished = asyncio.get_running_loop().create_future()
                    self.number += 1
                    job = group.create_task(self._recognize(
                        self.number, frames, finished, outgoing, publish))
                    jobs.add(job)
                    job.add_done_callback(jobs.discard)
                frames.put_nowait(chunk.pcm)
                if chunk.final:
                    frames.put_nowait(None)
                    finished.set_result((chunk, asyncio.get_running_loop().time()))
                    frames = None

    async def _recognize(self, number, frames, finished, outgoing, publish):
        loop = asyncio.get_running_loop()
        last_preview = -1.0

        def preview(text):
            nonlocal last_preview
            if number != self.number or loop.time() - last_preview < 0.2 or outgoing.full():
                return
            # M06 displays id=0 without consuming a final command sequence ID.
            outgoing.put_nowait({"type": "transcript", "id": 0, "text": text[:120]})
            last_preview = loop.time()

        async with asyncio.timeout(11):
            task = asyncio.create_task(self.backend.recognize(frames, preview))
            try:
                done, _ = await asyncio.wait([task, finished], return_when=asyncio.FIRST_COMPLETED)
                if finished not in done:
                    await task
                    raise RuntimeError("Premature ASR result")
                chunk, closed_at = finished.result()
                text = await asyncio.wait_for(task, 2.5)
            finally:
                task.cancel()
                await asyncio.gather(task, return_exceptions=True)
        if text:
            await publish(text, chunk.start if chunk.complete else None, chunk.end,
                          number, self.number, closed_at)
