import unittest

from protocol import AudioSegmenter


class AudioSegmenterTests(unittest.TestCase):
    def test_default_detects_low_volume_voice_but_not_quiet_noise(self):
        segmenter = AudioSegmenter(silence_ms=40)
        noise = b''.join((215 if i % 2 else 185).to_bytes(2, 'little', signed=True) for i in range(320))
        voice = b''.join((245 if i % 2 else 155).to_bytes(2, 'little', signed=True) for i in range(320))
        self.assertIsNone(segmenter.push(noise, 0))
        self.assertEqual(segmenter.buffered_bytes, 0)
        self.assertIsNone(segmenter.push(voice, 20))
        self.assertEqual(segmenter.buffered_bytes, len(voice))
        self.assertIsNone(segmenter.push(noise, 40))
        self.assertIsNotNone(segmenter.push(noise, 80))
    def test_silence_does_not_create_transcript(self):
        segmenter = AudioSegmenter()
        silent = bytes(640)
        self.assertIsNone(segmenter.push(silent, now_ms=0))
        self.assertIsNone(segmenter.push(silent, now_ms=600))

    def test_dc_offset_without_ac_audio_does_not_trigger_voice_activity(self):
        segmenter = AudioSegmenter(threshold=400)
        biased_silence = b"\x00\x10" * 320
        self.assertEqual(segmenter.rms(biased_silence), 0)
        self.assertIsNone(segmenter.push(biased_silence, now_ms=0))

    def test_voice_activity_uses_audio_variation_around_dc_offset(self):
        segmenter = AudioSegmenter(threshold=400, silence_ms=40)
        biased_voice = b"\x00\x18\x00\x08" * 160
        silence = b"\x00\x10" * 320
        self.assertIsNone(segmenter.push(biased_voice, now_ms=0))
        self.assertIsNone(segmenter.push(silence, now_ms=20))
        self.assertIsNotNone(segmenter.push(silence, now_ms=60))

    def test_speech_emits_after_six_hundred_ms_silence(self):
        segmenter = AudioSegmenter(threshold=50)
        speech = (b"\x00\x10\x00\x00" * 160)
        silence = bytes(640)
        self.assertIsNone(segmenter.push(speech, now_ms=0))
        self.assertIsNone(segmenter.push(silence, now_ms=500))
        utterance = segmenter.push(silence, now_ms=1100)
        self.assertEqual(utterance, speech + silence + silence)

    def test_speech_is_split_at_eight_seconds(self):
        segmenter = AudioSegmenter(threshold=50)
        speech = (b"\x00\x10\x00\x00" * 160)
        self.assertIsNone(segmenter.push(speech, now_ms=0))
        result = None
        for index in range(1, 401):
            item = segmenter.push(speech, now_ms=index * 20)
            if item is not None:
                result = item
                break
        self.assertEqual(len(result), 16000 * 2 * 8)

    def test_audio_queue_has_fixed_capacity(self):
        segmenter = AudioSegmenter(threshold=50, max_seconds=8)
        speech = b"\x00\x10\x00\x00" * 160
        for index in range(410):
            segmenter.push(speech, now_ms=index * 20)
        self.assertLessEqual(segmenter.buffered_bytes, 16000 * 2 * 8)


if __name__ == "__main__":
    unittest.main()
