"""Prepare a copy of mono PCM for recognition; raw capture stays unchanged."""

import numpy as np

from protocol import FRAME_SAMPLES


def prepare_pcm_for_recognition(pcm: bytes, gain: float = 8.0) -> bytes:
    if len(pcm) % 2:
        raise ValueError("PCM must contain complete 16-bit samples")
    samples = np.frombuffer(pcm, dtype='<i2').astype(np.float64)
    for start in range(0, len(samples), FRAME_SAMPLES):
        frame = samples[start:start + FRAME_SAMPLES]
        frame -= frame.mean()
    return np.clip(samples * gain, -32768, 32767).astype('<i2').tobytes()
