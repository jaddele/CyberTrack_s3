# PCB motion (TB6612FNG + MCP23008)

This module is exclusive to the new PCB. Do not initialize the legacy four-input
motor driver alongside it: the pins and LEDC resources overlap.

- XIAO D0 / GPIO1: PWM_B, left wheel; LEDC channel 4.
- XIAO D1 / GPIO2: PWM_A, right wheel; LEDC channel 5.
- MCP23008 at 0x20: GP0=A1, GP1=A2, GP2=B1, GP3=B2, GP4=STBY.
- GP5..GP7: outputs held low. PWM: 10 kHz, 8 bits.
- The caller initializes shared Wire on SDA GPIO3 / SCL GPIO4. The driver neither
  calls Wire.begin() nor changes its clock or timeout.

```cpp
#include <PcbMotion.h>
cybertrack::PcbMotion motors;

// After Wire.begin(3, 4):
cybertrack::PcbMotionConfig polarity;
polarity.invert_left = false;
polarity.invert_right = false;
bool ready = motors.begin(polarity); // PWM zero, preload OLAT=0 before IODIR=0
// Positive commands mean logical vehicle-forward; calibrate polarity on lifted wheels.
if (ready) motors.setWheels(80, 80);
// In the main loop (refresh a moving command within 750 ms):
motors.tick(millis());
// To coast/standby:
motors.stop();
```

Commands clamp independently to -255..255. Direction changes occur at zero PWM
and with STBY low; PWM resumes only after both expander writes acknowledge.
`status()` exposes `healthy`, `error`, `i2c_error`, and logical `left`/`right`.
Any I2C error forces PWM zero and latches a fault. Subsequent commands cannot drive
until a successful `begin()`. Standby clear on a failed bus is best effort; PWM
shutdown is local and independent of that bus. `stop()` clears STBY, directions,
and PWM; it never clears a fault. API calls belong to one task/owner.

`tick(now)` stops an active command after 750 ms without refresh, using unsigned
wrap-safe elapsed time. It requires regular loop servicing; it is not a hardware
watchdog. A timeout leaves the healthy driver available for a new command.

`StageSequence` in `PcbMotionLogic.h` offers an explicitly enabled one-shot bench
sequence: 5 seconds idle, 1 second forward (default duty 80), then permanently
stopped. Call `begin(now, enabled, duty)` once, then `update(now, healthy)`. Readiness
loss latches a sequence fault. A delayed loop skips an expired drive interval,
and repeated `begin` calls never rearm the demonstration. Disabled stays stopped.

Native verification (no Arduino or device needed):

```powershell
g++ -std=c++17 -Wall -Wextra -Werror -Ilib/pcb_motion/src test/pcb_motion_test.cpp -o "$env:TEMP/pcb_motion_test.exe"
& "$env:TEMP/pcb_motion_test.exe"
```

Electrical behavior checked against the manufacturers' register and control
references: [Microchip MCP23008 datasheet](https://ww1.microchip.com/downloads/en/DeviceDoc/MCP23008-MCP23S08-Data-Sheet-20001919F.pdf)
and [Toshiba TB6612FNG product documentation](https://toshiba.semicon-storage.com/us/semiconductor/product/motor-driver-ics/brushed-dc-motor-driver-ics/detail.TB6612FNG.html).
Vehicle polarity, actual PWM outputs, and motor movement still require bench
verification. Nothing in this module initializes I2S, camera, or display hardware.
