import tempfile
import unittest
import wave
from pathlib import Path

from capture import RawPcmCapture
from protocol import FRAME_BYTES, FRAME_SAMPLES


class RawPcmCaptureTests(unittest.TestCase):
    def test_manual_ten_second_recording_writes_wav_and_diagnostics(self):
        with tempfile.TemporaryDirectory() as directory:
            capture = RawPcmCapture(Path(directory))
            self.assertTrue(capture.start(seconds=10))
            self.assertFalse(capture.start(seconds=10))

            # A 1 kHz square wave with a DC offset exposes both metrics.
            frame = bytearray()
            for index in range(FRAME_SAMPLES):
                sample = 5000 if index % 2 else 1000
                frame.extend(sample.to_bytes(2, "little", signed=True))

            result = None
            for _ in range(10 * 50):
                result = capture.push(bytes(frame))

            self.assertIsNotNone(result)
            self.assertTrue(Path(result["file"]).is_file())
            self.assertAlmostEqual(result["dc_offset"], 3000, delta=1)
            self.assertAlmostEqual(result["ac_rms"], 2000, delta=1)
            self.assertEqual(result["peak"], 5000)
            self.assertAlmostEqual(result["clip_percent"], 0.0, delta=0.01)
            with wave.open(result["file"], "rb") as recorded:
                self.assertEqual(recorded.getnchannels(), 1)
                self.assertEqual(recorded.getframerate(), 16000)
                self.assertEqual(recorded.getnframes(), 16000 * 10)


if __name__ == "__main__":
    unittest.main()
