# PCB BLE adapter

`PcbBle.h` provides a single reusable `cybertrack::PcbBle` instance for an
ESP32 Arduino 2.x application. It preserves the `CyberTrack-S3` device name,
service `7b6a0001-75e8-4d21-a29e-2c6f8d0b0001` and writable characteristic
`7b6a0001-75e8-4d21-a29e-2c6f8d0b0002`.

- `bool begin()` starts the server and advertising; call during setup.
- `void poll()` restarts advertising after a disconnect, from the main loop.
- `bool takeCommand(PcbBleCommand &command)` takes the next event.
- `bool connected() const` reads the connection state safely.
- `bool consumeDisconnect()` consumes an independent sticky disconnect notice.
  Reconnection cannot erase it; reading it does not erase the Disconnect event.

Commands have `type` (`PcbBleCommandType::Drive`, `Stop`, or `Disconnect`),
signed `left`/`right` wheel requests, and `receivedAtMs`. The exact legacy
packets `F1`–`F3`, `B1`–`B3`, `L1`–`L3`, `R1`–`R3`, and `S` are accepted.
There is no trimming or case conversion. Levels map to 85, 170, and 255;
left turn requests a negative left wheel and positive right wheel.

The application owns physical PWM limits and a **750 ms watchdog**. Refresh
that watchdog only for a valid Drive event using its callback receipt time;
invalid writes produce no event. Stop and Disconnect events must stop motors.
Reconnection emits no movement, and queued movement is discarded on disconnect.
Writes received before the pending Disconnect event is consumed are discarded.

The eight-slot mailbox is protected by an ESP32 critical section. Overflow
discards queued movement and latches a Stop event; explicit `S` also takes
priority over queued movement. Drive writes are rejected until that Stop has
been consumed. Callbacks never control motors or restart advertising.
The pure parser and mailbox in `PcbBleProtocol.h` need no Arduino libraries and
are covered by `test/pcb_ble_test.cpp`.
