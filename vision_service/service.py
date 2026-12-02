"""LAN-only JPEG -> short QR identifier. Never follows QR content as instructions."""
import argparse
import json
import re
import socket
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

MAX_JPEG_BYTES = 65536
READ_TIMEOUT_SECONDS = 3.0


def valid_id(value):
    """Allow one short identifier, not prose, URLs, commands, or control text."""
    if not isinstance(value, str) or not value:
        return False
    try:
        if len(value.encode("utf-8", errors="strict")) > 64:
            return False
    except UnicodeError:
        return False
    return all(character in "_.-" or "a" <= character <= "z" or
               "A" <= character <= "Z" or "0" <= character <= "9" or
               0x3400 <= ord(character) <= 0x9FFF for character in value)


def jpeg_dimensions(data):
    """Read JPEG SOF before allocation so a small compressed bomb is rejected."""
    if not data.startswith(b"\xff\xd8"):
        raise ValueError("not JPEG")
    offset = 2
    while offset < len(data):
        if data[offset] != 0xFF:
            raise ValueError("bad marker")
        while offset < len(data) and data[offset] == 0xFF:
            offset += 1
        if offset >= len(data):
            break
        marker = data[offset]
        offset += 1
        if marker in (0xD8, 0xD9) or 0xD0 <= marker <= 0xD7:
            continue
        if offset + 2 > len(data):
            break
        length = int.from_bytes(data[offset:offset + 2], "big")
        if length < 2 or offset + length > len(data):
            break
        if marker in (0xC0, 0xC1, 0xC2):
            if length < 8:
                break
            height = int.from_bytes(data[offset + 3:offset + 5], "big")
            width = int.from_bytes(data[offset + 5:offset + 7], "big")
            if 0 < width <= 640 and 0 < height <= 480:
                return width, height
            raise ValueError("JPEG dimensions exceed 640x480")
        if marker == 0xDA:
            break
        offset += length
    raise ValueError("missing JPEG dimensions")


class QRDecoder:
    def __init__(self):
        import cv2
        import numpy
        self.cv2, self.numpy = cv2, numpy
        self.detector = cv2.QRCodeDetector()

    def __call__(self, data):
        jpeg_dimensions(data)
        image = self.cv2.imdecode(self.numpy.frombuffer(data, dtype=self.numpy.uint8), self.cv2.IMREAD_GRAYSCALE)
        if image is None:
            raise ValueError("invalid JPEG")
        text, _, _ = self.detector.detectAndDecode(image)
        return text


def encode_reply(status, identifier="", sequence=None):
    result = {"id": identifier, "status": status}
    if sequence is not None:
        result["sequence"] = sequence
    return json.dumps(result, ensure_ascii=True, separators=(",", ":")).encode("utf-8")


class VisionServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True
    request_queue_size = 2

    def __init__(self, address, decoder):
        self.decoder = decoder
        self.slot = threading.BoundedSemaphore(1)
        super().__init__(address, VisionHandler)

    def process_request(self, request, address):
        # Acquire before creating a thread: even incomplete/slow bodies occupy
        # the only slot. There is no unbounded collection of waiting threads.
        if not self.slot.acquire(blocking=False):
            body = encode_reply("busy")
            try:
                request.settimeout(0.1)
                # Drain a bounded normal request before close. Closing a Windows
                # socket with unread request bytes can reset it before the client
                # receives the 503. This uses no extra thread or decoder slot.
                deadline = time.monotonic() + 0.1
                pending = bytearray()
                while len(pending) < MAX_JPEG_BYTES + 1024:
                    remaining = deadline - time.monotonic()
                    if remaining <= 0:
                        break
                    request.settimeout(remaining)
                    chunk = request.recv(min(8192, MAX_JPEG_BYTES + 1024 - len(pending)))
                    if not chunk:
                        break
                    pending.extend(chunk)
                    boundary = pending.find(b"\r\n\r\n")
                    if boundary >= 0:
                        match = re.search(rb"(?im)^Content-Length: *([0-9]{1,10})\r?$", pending[:boundary])
                        expected = int(match[1]) if match else 0
                        if expected > MAX_JPEG_BYTES or len(pending) >= boundary + 4 + expected:
                            break
                request.settimeout(0.1)
                request.sendall(b"HTTP/1.0 503 Service Unavailable\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: " + str(len(body)).encode() + b"\r\n\r\n" + body)
            except OSError:
                pass
            finally:
                self.shutdown_request(request)
            return
        try:
            super().process_request(request, address)
        except Exception:
            self.slot.release()
            raise

    def process_request_thread(self, request, address):
        try:
            super().process_request_thread(request, address)
        finally:
            self.slot.release()


class VisionHandler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"

    def setup(self):
        super().setup()
        self.connection.settimeout(READ_TIMEOUT_SECONDS)

    def log_message(self, format, *args):
        pass  # Do not log decoded text, frames, or LAN client identifiers.

    def reply(self, code, status, identifier="", sequence=None):
        body = encode_reply(status, identifier, sequence)
        self.send_response(code)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(body)
        self.close_connection = True

    def do_POST(self):
        sequence = None
        try:
            if self.path != "/qr":
                self.reply(404, "failure")
                return
            raw_sequence = self.headers.get("X-Frame-Sequence")
            if raw_sequence is not None:
                if not re.fullmatch(r"[0-9]{1,10}", raw_sequence) or int(raw_sequence) > 0xFFFFFFFF:
                    self.reply(400, "failure")
                    return
                sequence = int(raw_sequence)
            lengths = self.headers.get_all("Content-Length", [])
            if self.headers.get("Transfer-Encoding") or len(lengths) != 1 or not re.fullmatch(r"[0-9]{1,10}", lengths[0]):
                self.reply(400, "failure", sequence=sequence)
                return
            length = int(lengths[0])
            if length <= 0 or length > MAX_JPEG_BYTES:
                self.reply(413 if length > MAX_JPEG_BYTES else 400, "failure", sequence=sequence)
                return
            if self.headers.get_content_type() != "image/jpeg":
                self.reply(415, "failure", sequence=sequence)
                return
            deadline = time.monotonic() + READ_TIMEOUT_SECONDS
            data = bytearray()
            while len(data) < length:
                remaining = deadline - time.monotonic()
                if remaining <= 0:
                    raise TimeoutError()
                self.connection.settimeout(remaining)
                block = self.rfile.read1(min(8192, length - len(data)))
                if not block:
                    raise ValueError("incomplete body")
                data.extend(block)
            identifier = self.server.decoder(bytes(data))
            if not identifier:
                self.reply(200, "no_qr", sequence=sequence)
            elif not valid_id(identifier):
                self.reply(200, "invalid_id", sequence=sequence)
            else:
                self.reply(200, "ok", identifier, sequence)
        except (socket.timeout, TimeoutError):
            self.reply(408, "failure", sequence=sequence)
        except (ValueError, UnicodeError):
            self.reply(400, "failure", sequence=sequence)
        except (BrokenPipeError, ConnectionResetError):
            pass
        except Exception:
            self.reply(500, "failure", sequence=sequence)


def make_server(host="0.0.0.0", port=8766, decoder=None):
    return VisionServer((host, port), QRDecoder() if decoder is None else decoder)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="0.0.0.0")
    parser.add_argument("--port", type=int, default=8766)
    args = parser.parse_args()
    with make_server(args.host, args.port) as server:
        print(f"QR service listening on {args.host}:{args.port}; local decoding only", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
