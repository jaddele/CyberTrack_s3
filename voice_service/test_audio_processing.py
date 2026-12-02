import unittest
import numpy as np
from audio_processing import prepare_pcm_for_recognition


class RecognitionAudioTests(unittest.TestCase):
    def test_dc_removed_and_signal_amplified(self):
        samples = np.array([1100, 900] * 160, dtype='<i2')
        output = np.frombuffer(prepare_pcm_for_recognition(samples.tobytes()), dtype='<i2')
        self.assertEqual(output.tolist(), [800, -800] * 160)

    def test_saturates_instead_of_integer_overflow(self):
        samples = np.array([11000, -11000] * 160, dtype='<i2')
        output = np.frombuffer(prepare_pcm_for_recognition(samples.tobytes()), dtype='<i2')
        self.assertEqual(output.tolist(), [32767, -32768] * 160)

    def test_quiet_dc_input_remains_silence(self):
        samples = np.array([200] * 320, dtype='<i2')
        self.assertEqual(prepare_pcm_for_recognition(samples.tobytes()), bytes(640))


if __name__ == '__main__':
    unittest.main()
