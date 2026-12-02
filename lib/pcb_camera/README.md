# M05 camera worker

`src/PcbCamera.h` exposes a single `pcb_camera` instance. It never starts Wi-Fi,
reads credentials, changes motion, or uses the voice protocol. Initialize Wi-Fi
elsewhere and use the PC's literal IPv4 LAN address:

```cpp
#include <PcbCamera.h>

// setup(): true means the asynchronous worker started, not hardware validation.
bool started = pcb_camera::begin("192.168.1.10", 8766);

// loop(): these operations never wait for capture or the network.
pcb_camera::poll();
pcb_camera::Result result;
if (pcb_camera::takeResult(result)) {
  // Display result.id only for Status::ok; clear the display for other states.
}
auto state = pcb_camera::status();
const char* label = pcb_camera::statusName(state);
```

`Result` contains a bounded `String id` (max 64 UTF-8 bytes), `Status status`, and
`uint32_t sequence`. Status values are `initializing`, `scanning`, `notConnected`,
`noQr`, `ok`, `failure`; `statusName()` returns lowercase strings including
`not_connected` and `no_qr`. A failed `takeResult` also clears the supplied
result's ID. Call `begin` once; subsequent calls while running are idempotent.
To change the PC endpoint, restart the board. A hostname is deliberately
rejected to avoid DNS retry delays.

The core-0 worker uses priority 1 and an 8 KiB stack. Camera initialization and
frame retrieval stay on that worker. It acquires/uploads at most one JPEG each
second, with one request in flight, a 64 KiB JPEG limit, and one overwrite-only
fixed-size result queue. Camera uses JPEG QVGA, quality 12, PSRAM and two
`CAMERA_GRAB_LATEST` frame buffers: hardware continuously refreshes those
buffers so the once-per-second acquisition is recent. Frames more than 500 ms
old are rejected. TCP connect has a 500 ms deadline and all send/receive work
shares an absolute 2.5 second deadline. Replies are capped at 1.5 KiB total and
512 bytes of JSON. No HTTP redirects, TLS, chunked bodies or retries of an old
frame are used. Only the matching echoed `sequence` is accepted. Results expire
after 3.5 seconds; each new attempt removes an unread prior result. Wi-Fi loss,
no QR, and failure all clear the ID. Consumers should also clear a previously
displayed ID while status is `scanning`, disconnected or failed.

Every acquired frame is returned after use. Initialization failures deinitialize
the camera; null capture deinitializes and retries initialization later. Worker
creation failure deletes its queue. Camera initialization failures retry after
five seconds; PSRAM is required. No worker teardown API is needed because this
module lives for the firmware lifetime.

## Hardware resources

Pins match the installed Arduino ESP32 framework's
`libraries/ESP32/examples/Camera/CameraWebServer/camera_pins.h`,
`CAMERA_MODEL_XIAO_ESP32S3` branch:

| Signal | GPIO |
| --- | --- |
| XCLK / SIOD / SIOC | 10 / 40 / 39 |
| Y9 / Y8 / Y7 / Y6 | 48 / 11 / 12 / 14 |
| Y5 / Y4 / Y3 / Y2 | 16 / 18 / 17 / 15 |
| VSYNC / HREF / PCLK | 38 / 47 / 13 |
| RESET / PWDN | -1 / -1 |

Camera clock owns **LEDC channel 0, timer 0**, 20 MHz. Motor PWM must reserve
those resources and use other timers/channels. On ESP32-S3 the camera peripheral
is LCD_CAM; PDM microphone remains on GPIO 41/42, I2S0, and amplifier output on
GPIO 5/6/43, I2S1. This module does not install or reconfigure either audio I2S
driver. Hardware concurrency still needs a physical acceptance test.

## Checks

Host-native validation (UTF-8, 64-byte limit, short-ID format, stale sequences):

```powershell
g++ -std=c++17 -Wall -Wextra -pedantic lib/pcb_camera/test_protocol.cpp -o lib/pcb_camera/test_protocol.exe
.\lib\pcb_camera\test_protocol.exe
```

Use the root M05 PlatformIO environment for the integrated firmware build;
this module uses the existing ArduinoJson 7 and bundled esp32-camera/Wi-Fi
libraries. Do not flash during build verification. PC endpoint documentation
is in `../../vision_service/README.md`.
