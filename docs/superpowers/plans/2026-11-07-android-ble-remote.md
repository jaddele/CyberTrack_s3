# Android BLE Remote Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Implement the first firmware slice for Android BLE remote control on the Seeed XIAO ESP32-S3, with direction, three speed levels, stop, disconnect stop, and command-timeout stop.

**Architecture:** A hardware-independent motion controller owns the current command and watchdog. A BLE GATT adapter parses short text commands and forwards them to that controller. A motor-output backend stays behind the motion boundary until the driver pins, chip, and power wiring are confirmed.

**Tech Stack:** PlatformIO, Arduino framework on ESP32-S3, ESP32 BLE GATT API, portable C++11 core tests.

**Spec:** `docs/PROJECT.md`, `docs/HARDWARE.md`, `docs/PROGRESS.md`, `docs/roles/firmware.md`.

## Global Constraints

- Use `board = seeed_xiao_esp32s3`; do not use `BluetoothSerial` or classic Bluetooth SPP.
- Keep motion decisions independent from BLE and future voice/agent input sources.
- Do not assign motor GPIOs or assume the driver chip or electrical behavior before hardware confirmation.
- BLE movement commands expire after 750 ms; disconnect immediately requests stop.
- BLE commands are `F1`/`F2`/`F3`, `B1`/`B2`/`B3`, `L1`/`L2`/`L3`, `R1`/`R2`/`R3`, and `S` (stop). A held button must refresh its movement command; button release sends `S`.

## Review Focus

- Invalid or malformed BLE packets must not create motion; test parser rejection.
- Invalid speed levels must not create motion; test boundary values 0 and 4.
- A command must stop at timeout, including `millis()` rollover; test both.
- BLE disconnect must force a stop; test motion state after disconnect.
- The project must compile for ESP32-S3, not the previous ESP32 Dev Module; verify build environment metadata and target build.

---

### Task 1: Motion Command Core

**Files:**
- Create: `lib/motion_control/src/MotionController.h`
- Create: `lib/motion_control/src/MotionController.cpp`
- Create: `test/motion_control_test.cpp`

**Interfaces:**
- `MotionController::submit(direction, speedLevel, nowMs)` accepts a validated command.
- `MotionController::setConnected(connected, nowMs)` enables motion only while BLE is connected.
- `MotionController::update(nowMs)` returns signed left/right PWM values in `[-255, 255]` and applies timeout stop.

- [x] Write tests for direction/speed mapping, explicit stop, disconnect stop, timeout stop, invalid speed, and timer rollover.
- [x] Run the tests and confirm the expected missing-interface failure.
- [x] Implement the minimal portable controller and rerun tests.

### Task 2: BLE GATT Input

**Files:**
- Create: `lib/ble_remote/src/BleRemote.h`
- Create: `lib/ble_remote/src/BleRemote.cpp`
- Modify: `src/main.cpp`

**Interfaces:**
- BLE peripheral exposes one custom GATT service and one write characteristic.
- BLE adapter sends parsed commands and connection state to `MotionController`; it never writes motor GPIOs.

- [x] Add parser tests for supported commands and malformed input.
- [x] Implement the GATT adapter with queued callback events and disconnect-triggered stop.
- [x] Build the ESP32-S3 firmware and document service/characteristic UUIDs and command format.

### Task 3: Hardware Handoff

**Files:**
- Modify: `docs/PROGRESS.md`
- Modify: `docs/HARDWARE.md` only after new physical facts are confirmed.

- [x] Record implemented software behavior and actual verification results.
- [x] Record that motor GPIO output remains pending confirmed driver/power/wiring details; do not mark the full drive goal complete until outputs are connected and physically verified.
