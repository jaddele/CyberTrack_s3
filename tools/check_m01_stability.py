"""Observe M01 USB logs without enabling wheels, microphone or speaker."""
import argparse
from pathlib import Path
import time
import re
import serial


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True)
    parser.add_argument("--seconds", type=float, default=20)
    parser.add_argument("--log", type=Path, required=True)
    args = parser.parse_args()
    if not 10 <= args.seconds <= 60:
        parser.error("observation must last 10 to 60 seconds")
    captured = bytearray()
    error = None
    try:
        with serial.Serial(args.port, 115200, timeout=0.2, write_timeout=1) as connection:
            connection.dtr = True
            connection.rts = False
            connection.reset_input_buffer()  # Ignore old logs buffered before this observation.
            connection.write(b"0\ni\nu\n?\n")  # Stop, inspect bus, exercise the normal UI.
            connection.flush()
            until = time.monotonic() + args.seconds
            next_status = time.monotonic() + 2
            while time.monotonic() < until:
                captured.extend(connection.read(2048))
                if time.monotonic() >= next_status:
                    connection.write(b"?\n")
                    connection.flush()
                    next_status = time.monotonic() + 2
    except serial.SerialException as exception:
        error = str(exception)
    args.log.parent.mkdir(parents=True, exist_ok=True)
    args.log.write_bytes(captured)
    failed = error is not None or any(marker in captured.lower() for marker in (
        b"task_wdt", b"abort() was called", b"rebooting...", b"guru meditation",
    ))
    samples = [tuple(map(int, match)) for match in re.findall(
        rb"M01 STATUS: uptime=(\d+) ms; L=(-?\d+) R=(-?\d+);", captured)]
    # Require live replies; an empty log cannot establish a running application.
    live = len(samples) >= 3 and all(left == right == 0 for _, left, right in samples)
    live = live and all(b[0] > a[0] for a, b in zip(samples, samples[1:]))
    if not live: failed = True
    print(f"Observed {args.port} for up to {args.seconds:g}s; log: {args.log}")
    if failed:
        print(error or captured.decode("utf-8", errors="replace")[-3500:])
        print("FAILED: watchdog/crash/USB error, missing live status or nonzero commanded wheel detected.")
        return 1
    print(f"No watchdog/reboot; {len(samples)} live status replies with increasing uptime and zero wheel commands.")
    print("Screen appearance and module tests still require physical verification.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
