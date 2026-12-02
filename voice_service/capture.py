"""Bounded, manually triggered raw microphone capture for bench diagnosis."""

from datetime import datetime
from pathlib import Path
import wave

import numpy as np

from protocol import FRAME_BYTES, FRAME_SAMPLES, SAMPLE_RATE


class RawPcmCapture:
    def __init__(self, output_dir):
        self.output_dir = Path(output_dir)
        self._frames = []
        self._target_frames = 0
        self.listeners = []
        self.last_result = None

    @property
    def active(self):
        return self._target_frames > 0

    def start(self, seconds=10):
        if self.active or not 1 <= seconds <= 10:
            return False
        self._frames = []
        self._target_frames = seconds * (SAMPLE_RATE // FRAME_SAMPLES)
        self.last_result = None
        return True

    def add_listener(self, queue):
        if queue not in self.listeners:
            self.listeners.append(queue)

    def remove_listener(self, queue):
        if queue in self.listeners:
            self.listeners.remove(queue)

    def push(self, frame):
        if not self.active:
            return None
        if len(frame) != FRAME_BYTES:
            raise ValueError(f"expected {FRAME_BYTES} bytes per PCM frame")
        self._frames.append(frame)
        if len(self._frames) < self._target_frames:
            return None

        pcm = b"".join(self._frames)
        self._frames = []
        self._target_frames = 0
        self.output_dir.mkdir(parents=True, exist_ok=True)
        filename = "mic_capture_" + datetime.now().strftime("%Y%m%d_%H%M%S_%f") + ".wav"
        output_path = self.output_dir / filename
        with wave.open(str(output_path), "wb") as wav_file:
            wav_file.setnchannels(1)
            wav_file.setsampwidth(2)
            wav_file.setframerate(SAMPLE_RATE)
            wav_file.writeframes(pcm)

        self.last_result = {
            "file": str(output_path.resolve()),
            "frames": self._expected_frames_from_pcm(pcm),
            "seconds": len(pcm) / (SAMPLE_RATE * 2),
            **self._metrics(pcm),
        }
        return self.last_result

    @staticmethod
    def _expected_frames_from_pcm(pcm):
        return len(pcm) // FRAME_BYTES

    @staticmethod
    def _metrics(pcm):
        samples = np.frombuffer(pcm, dtype="<i2").astype(np.float64)
        dc_offset = float(samples.mean())
        centered = samples - dc_offset
        ac_rms = float(np.sqrt(np.mean(centered * centered)))
        clipped = int(np.count_nonzero(np.abs(samples) >= 32760))

        dominant_hz = 0
        if ac_rms >= 1:
            windowed = centered * np.hanning(samples.size)
            spectrum = np.abs(np.fft.rfft(windowed))
            frequencies = np.fft.rfftfreq(samples.size, d=1.0 / SAMPLE_RATE)
            band = (frequencies >= 50) & (frequencies <= SAMPLE_RATE / 2)
            if np.any(band):
                dominant_hz = int(round(float(frequencies[band][np.argmax(spectrum[band])])))

        return {
            "dc_offset": round(dc_offset, 1),
            "ac_rms": round(ac_rms, 1),
            "peak": int(np.max(np.abs(samples))),
            "clip_percent": round(clipped * 100.0 / samples.size, 3),
            "dominant_hz": dominant_hz,
        }

    def publish(self, result):
        message = {
            "type": "recording",
            "status": "complete",
            **result,
        }
        for queue in self.listeners:
            if queue.full():
                try:
                    queue.get_nowait()
                except Exception:
                    pass
            try:
                queue.put_nowait(message)
            except Exception:
                pass
