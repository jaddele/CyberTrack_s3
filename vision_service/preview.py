"""Run the QR service with an optional preview bound to this computer."""

import argparse
import threading
import time
from http.server import BaseHTTPRequestHandler, HTTPServer
from urllib.parse import quote

from service import QRDecoder, make_server, valid_id


PAGE = """<!doctype html>
<html lang="zh-CN">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>CyberTrack 摄像头</title>
<style>
body { font: 16px system-ui; max-width: 42rem; margin: 2rem auto; padding: 0 1rem; }
img { width: 100%; height: auto; image-rendering: pixelated; }
</style>
<h1>CyberTrack 摄像头</h1>
<p id="status">等待小车上传画面</p>
<img id="frame" hidden alt="小车摄像头当前画面">
<script>
const frame = document.getElementById('frame');
const status = document.getElementById('status');
async function refresh() {
  try {
    const response = await fetch('/frame.jpg', {cache: 'no-store'});
    if (!response.ok) throw new Error();
    const nextUrl = URL.createObjectURL(await response.blob());
    if (frame.hasAttribute('src')) URL.revokeObjectURL(frame.src);
    frame.src = nextUrl;
    frame.hidden = false;
    const id = response.headers.get('X-QR-Id');
    status.textContent = id ? '二维码 ID · ' + decodeURIComponent(id) : '正在接收小车画面 · 未识别到二维码';
  } catch (_) {
    if (frame.hasAttribute('src')) URL.revokeObjectURL(frame.src);
    frame.removeAttribute('src');
    frame.hidden = true;
    status.textContent = '等待小车上传画面';
  }
  setTimeout(refresh, 700);
}
refresh();
</script>
""".encode()


class LatestFrame:
    def __init__(self):
        self.decode = QRDecoder()
        self.lock = threading.Lock()
        self.frame = (b"", "")
        self.received_at = 0.0

    def __call__(self, jpeg):
        code = self.decode(jpeg)
        with self.lock:
            self.frame = (jpeg, code if valid_id(code) else "")
            self.received_at = time.monotonic()
        return code

    def current(self):
        with self.lock:
            return self.frame if time.monotonic() - self.received_at < 4 else (b"", "")


class PreviewHandler(BaseHTTPRequestHandler):
    timeout = 2.0

    def do_GET(self):
        # Serve only a page and the most recent decoded frame. The listener is
        # loopback only, and the browser is not allowed to cache these responses.
        if self.headers.get("Host") != f"127.0.0.1:{self.server.server_port}":
            self.reply(403, "text/plain", b"")
        elif self.path == "/":
            self.reply(200, "text/html; charset=utf-8", PAGE)
        elif self.path == "/frame.jpg":
            frame, code = self.server.latest_frame.current()
            self.reply(200 if frame else 503, "image/jpeg", frame, code)
        else:
            self.reply(404, "text/plain", b"")

    def reply(self, status, content_type, body, code=""):
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("Cross-Origin-Resource-Policy", "same-origin")
        if code:
            self.send_header("X-QR-Id", quote(code))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, *_args):
        pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="192.168.137.1", help="PC hotspot IPv4")
    parser.add_argument("--port", type=int, default=8766, help="Camera upload port")
    parser.add_argument("--preview-port", type=int, default=8767)
    args = parser.parse_args()
    latest_frame = LatestFrame()
    with make_server(args.host, args.port, latest_frame) as qr_server:
        with HTTPServer(("127.0.0.1", args.preview_port), PreviewHandler) as preview:
            preview.latest_frame = latest_frame
            worker = threading.Thread(target=preview.serve_forever, daemon=True)
            worker.start()
            print(f"Camera upload: {args.host}:{qr_server.server_port}", flush=True)
            print(f"Local preview: http://127.0.0.1:{preview.server_port}", flush=True)
            try:
                qr_server.serve_forever()
            except KeyboardInterrupt:
                pass
            finally:
                preview.shutdown()
                worker.join()


if __name__ == "__main__":
    main()
