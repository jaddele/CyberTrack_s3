"""Small, bounded PCM voice-activity segmenter used by the LAN service."""

import math
import struct
from collections import deque


SAMPLE_RATE = 16_000
FRAME_SAMPLES = 320
FRAME_BYTES = FRAME_SAMPLES * 2
FRAME_MS = FRAME_SAMPLES * 1000 // SAMPLE_RATE


class AudioSegmenter:
    def __init__(self, threshold=40, silence_ms=450, max_seconds=8, pre_roll_ms=200):
        self.threshold = threshold
        self.silence_ms = silence_ms
        max_frames = int(max_seconds * 1000 // FRAME_MS)
        if max_frames < 1:
            raise ValueError("max_seconds must allow at least one PCM frame")
        self.max_bytes = max_frames * FRAME_BYTES
        # Reserve one slot for the first loud frame. Retain the car's original
        # timestamp, since missing frames make subtraction unreliable.
        capacity = min(pre_roll_ms // FRAME_MS, max_frames - 1)
        self._pre_roll = deque(maxlen=capacity)
        self._pcm = bytearray()
        self._start_ms = None
        self.utterance_start_ms = None
        self._silence_started = None
        self.last_rms = 0
        self.last_dc_offset = 0

    @property
    def buffered_bytes(self):
        return len(self._pcm)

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

    def _finish(self):
        utterance = bytes(self._pcm)
        # Full chunks and their continuations are subtitles only, until a pause.
        self.utterance_start_ms = self._start_ms if len(utterance) < self.max_bytes else None
        self._pcm.clear()
        self._start_ms = None
        self._silence_started = None
        return utterance

    def push(self, frame, now_ms, captured_ms=None):
        """Use server time for pauses and device time for command freshness."""
        self.last_rms = self.rms(frame)
        self.last_dc_offset = sum(struct.unpack("<320h", frame)) // FRAME_SAMPLES
        speaking = self.last_rms >= self.threshold

        if not self._pcm:
            if not speaking:
                self._pre_roll.append((frame, captured_ms))
                return None
            self._start_ms = self._pre_roll[0][1] if self._pre_roll else captured_ms
            for previous, _ in self._pre_roll:
                self._pcm.extend(previous)
            self._pre_roll.clear()

        if speaking:
            self._silence_started = None
            if len(self._pcm) + len(frame) > self.max_bytes:
                utterance = self._finish()
                self._pcm.extend(frame)
                return utterance
            self._pcm.extend(frame)
            return None

        if self._silence_started is None:
            self._silence_started = now_ms
        if len(self._pcm) + len(frame) <= self.max_bytes:
            self._pcm.extend(frame)
        if now_ms - self._silence_started < self.silence_ms:
            return None

        return self._finish()
