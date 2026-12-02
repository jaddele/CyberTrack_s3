"""Small, bounded PCM voice-activity segmenter used by the LAN service."""

import math
import struct


SAMPLE_RATE = 16_000
FRAME_SAMPLES = 320
FRAME_BYTES = FRAME_SAMPLES * 2


class AudioSegmenter:
    def __init__(self, threshold=40, silence_ms=600, max_seconds=8):
        self.threshold = threshold
        self.silence_ms = silence_ms
        self.max_bytes = SAMPLE_RATE * 2 * max_seconds
        self._frames = []
        self._buffered_bytes = 0
        self._active = False
        self._silence_started = None
        self.last_rms = 0
        self.last_dc_offset = 0

    @property
    def buffered_bytes(self):
        return self._buffered_bytes

    @staticmethod
    def rms(frame):
        if len(frame) != FRAME_BYTES:
            raise ValueError(f"expected {FRAME_BYTES} bytes per PCM frame")
        samples = struct.unpack("<320h", frame)
        dc_offset = sum(samples) // len(samples)
        return math.isqrt(
            sum((sample - dc_offset) * (sample - dc_offset) for sample in samples)
            // len(samples)
        )

    def _reset(self):
        self._frames.clear()
        self._buffered_bytes = 0
        self._active = False
        self._silence_started = None

    def push(self, frame, now_ms):
        self.last_rms = self.rms(frame)
        self.last_dc_offset = sum(struct.unpack("<320h", frame)) // FRAME_SAMPLES
        speaking = self.last_rms >= self.threshold

        if speaking:
            self._active = True
            self._silence_started = None
            if self._buffered_bytes + len(frame) > self.max_bytes:
                utterance = b"".join(self._frames)
                self._reset()
                self._active = True
                self._frames.append(frame)
                self._buffered_bytes = len(frame)
                return utterance
            self._frames.append(frame)
            self._buffered_bytes += len(frame)
            return None

        if not self._active:
            return None

        if self._silence_started is None:
            self._silence_started = now_ms
        if self._buffered_bytes + len(frame) <= self.max_bytes:
            self._frames.append(frame)
            self._buffered_bytes += len(frame)
        if now_ms - self._silence_started < self.silence_ms:
            return None

        utterance = b"".join(self._frames)
        self._reset()
        return utterance
