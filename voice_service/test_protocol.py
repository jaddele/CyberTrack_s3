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
        self.assertEqual(segmenter.buffered_bytes, len(noise + voice))
        self.assertIsNone(segmenter.push(noise, 40))
        self.assertEqual(segmenter.push(noise, 80), noise + voice + noise * 2)

    def test_only_last_ten_quiet_frames_are_kept_and_never_reused(self):
        segmenter = AudioSegmenter(silence_ms=20)
        quiet = [bytes([i, 0]) * 320 for i in range(30)]
        speech = b"\x00\x10\x00\x00" * 160
        for i, frame in enumerate(quiet):
            self.assertIsNone(segmenter.push(frame, i * 20))
        self.assertEqual(segmenter.buffered_bytes, 0)
        for prefix in (b"".join(quiet[-10:]), b""):
            segmenter.push(speech, 600)
            segmenter.push(quiet[0], 620)
            self.assertEqual(segmenter.push(quiet[0], 640), prefix + speech + quiet[0] * 2)

    def test_forced_split_is_subtitle_only_until_pause(self):
        # Fractional frame budgets must also suppress both halves of a split.
        segmenter = AudioSegmenter(max_seconds=1.01, silence_ms=20)
        speech = b"\x00\x10\x00\x00" * 160
        for i in range(50):
            self.assertIsNone(segmenter.push(speech, i * 20, i * 20))
        self.assertEqual(segmenter.push(speech, 1000, 1000), speech * 50)
        self.assertIsNone(segmenter.utterance_start_ms)
        segmenter.push(bytes(640), 1020, 1020)
        self.assertIsNotNone(segmenter.push(bytes(640), 1040, 1040))
        self.assertIsNone(segmenter.utterance_start_ms)
        segmenter.push(speech, 1060, 0)
        segmenter.push(bytes(640), 1080, 20)
        self.assertIsNotNone(segmenter.push(bytes(640), 1100, 40))
        self.assertEqual(segmenter.utterance_start_ms, 0)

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

    def test_default_ends_after_450_ms_of_silence(self):
        segmenter = AudioSegmenter(threshold=50)
        speech = (b"\x00\x10\x00\x00" * 160)
        silence = bytes(640)
        self.assertIsNone(segmenter.push(speech, now_ms=0))
        self.assertIsNone(segmenter.push(silence, now_ms=500))
        self.assertIsNone(segmenter.push(silence, now_ms=949))
        utterance = segmenter.push(silence, now_ms=950)
        self.assertEqual(utterance, speech + silence * 3)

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
