import http.client
import json
import socket
import threading
import unittest

import sys
from pathlib import Path
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from service import make_server, valid_id, jpeg_dimensions


class VisionServiceTest(unittest.TestCase):
    def setUp(self):
        self.decoded = "PCB-01"
        self.server = make_server("127.0.0.1", 0, lambda data: self.decoded)
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.addCleanup(self.stop)

    def stop(self):
        self.server.shutdown()
        self.server.server_close()
        self.thread.join()

    def request(self, body=b"\xff\xd8jpeg\xff\xd9", headers=None, path="/qr"):
        connection = http.client.HTTPConnection(*self.server.server_address, timeout=3)
        try:
            connection.request("POST", path, body, headers or {"Content-Type": "image/jpeg"})
            response = connection.getresponse()
            return response.status, json.loads(response.read())
        finally:
            connection.close()

    def test_returns_id_and_echoes_frame_sequence(self):
        code, result = self.request(headers={"Content-Type": "image/jpeg", "X-Frame-Sequence": "7"})
        self.assertEqual((code, result), (200, {"id": "PCB-01", "status": "ok", "sequence": 7}))

    def test_no_qr_clears_prior_identifier(self):
        self.request()
        self.decoded = ""
        self.assertEqual(self.request(), (200, {"id": "", "status": "no_qr"}))

    def test_rejects_url_and_instruction_payloads(self):
        for value in ["https://example.com", "run motor forward", "A" * 65, "bad\nID", "\ud800"]:
            with self.subTest(value=repr(value)):
                self.assertFalse(valid_id(value))
        self.assertTrue(valid_id("板卡-01"))
        self.assertFalse(valid_id("板" * 22))
        self.decoded = "https://example.com"
        self.assertEqual(self.request(), (200, {"id": "", "status": "invalid_id"}))

    def test_validates_body_type_length_sequence_and_path(self):
        cases = [
            (b"", {"Content-Type": "image/jpeg"}, "/qr", 400),
            (b"x", {"Content-Type": "text/plain"}, "/qr", 415),
            (b"x" * 65537, {"Content-Type": "image/jpeg"}, "/qr", 413),
            (b"x", {"Content-Type": "image/jpeg", "X-Frame-Sequence": "-1"}, "/qr", 400),
            (b"x", {"Content-Type": "image/jpeg"}, "/bad", 404),
        ]
        for body, headers, path, expected in cases:
            with self.subTest(expected=expected):
                code, result = self.request(body, headers, path)
                self.assertEqual(code, expected)
                self.assertEqual(result["id"], "")

    def test_missing_duplicate_and_chunked_lengths_are_rejected(self):
        for extra in [b"", b"Content-Length: 1\r\nContent-Length: 1\r\n",
                      b"Transfer-Encoding: chunked\r\nContent-Length: 1\r\n"]:
            with self.subTest(extra=extra):
                with socket.create_connection(self.server.server_address, timeout=3) as client:
                    client.sendall(b"POST /qr HTTP/1.0\r\nContent-Type: image/jpeg\r\n" + extra + b"\r\nx")
                    response = client.makefile("rb")
                    self.assertIn(b"400", response.readline())
                    response.close()

    def test_decoder_failure_is_json_and_next_request_recovers(self):
        def fail(data):
            raise ValueError("bad jpeg")
        self.server.decoder = fail
        self.assertEqual(self.request(), (400, {"id": "", "status": "failure"}))
        self.server.decoder = lambda data: "PCB-02"
        self.assertEqual(self.request(), (200, {"id": "PCB-02", "status": "ok"}))

    def test_second_connection_rejected_while_one_decode_is_active(self):
        entered, release = threading.Event(), threading.Event()
        def slow(data):
            entered.set()
            release.wait(2)
            return "PCB-01"
        self.server.decoder = slow
        first = threading.Thread(target=self.request)
        first.start()
        try:
            self.assertTrue(entered.wait(1))
            code, result = self.request()
            self.assertEqual((code, result), (503, {"id": "", "status": "busy"}))
        finally:
            release.set()
            first.join()


class JpegSafetyTest(unittest.TestCase):
    def test_reads_small_dimensions_and_rejects_oversized_or_truncated_jpeg(self):
        self.assertEqual(jpeg_dimensions(b"\xff\xd8\xff\xc0\x00\x08\x08\x00\xf0\x01\x40\x00"), (320, 240))
        for value in [b"not jpeg", b"\xff\xd8", b"\xff\xd8\xff\xc0\x00\x08\x08\xff\xff\xff\xff\x00"]:
            with self.subTest(value=value):
                with self.assertRaises(ValueError):
                    jpeg_dimensions(value)


class RealDecoderTest(unittest.TestCase):
    def test_generated_qr_decodes_and_blank_image_clears_id(self):
        try:
            import cv2
            import numpy as np
        except ImportError:
            self.skipTest("Install vision_service/requirements.txt for the real QR decoder test")
        from service import QRDecoder
        decoder = QRDecoder()
        qr = cv2.QRCodeEncoder_create().encode("PCB-01")
        qr = cv2.copyMakeBorder(qr, 4, 4, 4, 4, cv2.BORDER_CONSTANT, value=255)
        qr = cv2.resize(qr, (198, 198), interpolation=cv2.INTER_NEAREST)
        canvas = np.full((240, 320), 255, dtype=np.uint8)
        canvas[21:219, 61:259] = qr
        ok, jpeg = cv2.imencode(".jpg", canvas)
        self.assertTrue(ok)
        self.assertEqual(decoder(jpeg.tobytes()), "PCB-01")
        ok, blank = cv2.imencode(".jpg", np.full((240, 320), 255, dtype=np.uint8))
        self.assertTrue(ok)
        self.assertEqual(decoder(blank.tobytes()), "")
        with self.assertRaises(ValueError):
            decoder(b"bad jpeg")


if __name__ == "__main__":
    unittest.main()
