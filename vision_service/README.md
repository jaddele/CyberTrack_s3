# M05 local QR service

This independent service decodes camera JPEGs on the PC using OpenCV's
`QRCodeDetector`. It uses no cloud, voice-service environment, API key, frame
storage, URL following, or command execution. A QR contains a board identifier
such as `PCB-01`; the firmware may display it. Recognition never authorizes
vehicle movement.

## Start on Windows

Install Python **3.11**, then from the repository root run:

```powershell
.\vision_service\start.ps1
```

If `py -3.11` is unavailable, specify an installed interpreter:

```powershell
.\vision_service\start.ps1 -Python311 'C:\path\to\Python311\python.exe'
```

The script creates its own `vision_service/.venv`, installs the two pinned
dependencies, and starts port **8766**. It does not activate or modify
`voice_service/.venv`. Defaults bind to `0.0.0.0` so the board can reach the PC
over the LAN. For PC-only checks use `-BindAddress 127.0.0.1`; change the port
with `-Port 8766`. Stop with Ctrl+C. First installation needs package downloads;
decoding itself works offline. No credentials belong in these files.

The board must use the PC's literal LAN IPv4 address, not `0.0.0.0` or
`127.0.0.1`. Permit inbound TCP 8766 on the PC's private LAN if its firewall
blocks the board. This is a plain HTTP service for a trusted private LAN;
do not expose the port to the internet.

## Endpoint

`POST /qr` with `Content-Type: image/jpeg`, a single `Content-Length`, and at
most **65,536 bytes**. Chunked encoding is unsupported. `X-Frame-Sequence` is
optional for manual clients, a decimal unsigned 32-bit frame number; when
present it is echoed in JSON. The firmware always sends it and requires the
matching echo. Each connection handles one request and closes.

```json
{"id":"PCB-01","status":"ok","sequence":7}
```

| Status | HTTP | Meaning |
| --- | --- | --- |
| `ok` | 200 | Valid short board ID decoded |
| `no_qr` | 200 | Image decoded but no QR detected; `id` is empty |
| `invalid_id` | 200 | QR text fails the short-ID format; `id` is empty |
| `busy` | 503 | One request is already active; retry a later fresh frame |
| `failure` | 400/404/408/413/415/500 | Invalid JPEG/request, timeout, size/type/path, or decoder error |

Identifiers are 1–64 **UTF-8 bytes**, with ASCII letters/digits, `_`, `-`, `.`,
and CJK characters U+3400–U+9FFF only. Whitespace, control characters, URLs,
instruction sentences, malformed UTF-8 and longer text are rejected. Unicode
text is JSON-escaped on the wire and restored by the firmware parser.

Only one request/decoder can be active. The slot is reserved before creating
a thread; additional connections receive a bounded busy response. Request body
read time is limited to three seconds overall. The JPEG header is checked
before OpenCV allocation and dimensions must not exceed **640×480**; firmware
supplies **320×240** JPEG. No prior image or ID is reused after an error.

## Checks

```powershell
Push-Location vision_service
.\.venv\Scripts\python.exe -m unittest discover -s tests -v
Pop-Location
```

The suite covers real generated QR JPEG decoding and a blank JPEG, identifier
validation, fresh no-QR replies, sequence echo, request-size/type/path/header
validation, decoder failure recovery and simultaneous-client rejection.
Transport tests can also run using only Python's standard library; the real
OpenCV test skips when dependencies are absent. No physical board is required.

Files: `service.py` owns HTTP and decode behavior; `requirements.txt` pins
Python 3.11-compatible NumPy/OpenCV; `start.ps1` owns the independent environment;
`tests/test_service.py` contains the suite. Firmware API and resource ownership
are documented in `../lib/pcb_camera/README.md`.
