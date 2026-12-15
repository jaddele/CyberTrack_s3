#pragma once

#include <stdint.h>

namespace cybertrack {

// Defaults are electrical polarity only. Calibrate vehicle-forward on lifted wheels.
struct PcbMotionConfig {
  bool invert_left = false;
  bool invert_right = false;
};

enum class PcbMotionError : uint8_t { None, NotInitialized, PwmSetup, I2c };

struct PcbMotionStatus {
  bool healthy = false;
  PcbMotionError error = PcbMotionError::NotInitialized;
  uint8_t i2c_error = 0;
  int16_t left = 0;
  int16_t right = 0;
};

struct PcbWheelOutput {
  int16_t left;
  int16_t right;
  uint8_t left_pwm;
  uint8_t right_pwm;
  uint8_t directions;
};

inline int16_t clampPcbWheel(int value) {
  return static_cast<int16_t>(value < -255 ? -255 : value > 255 ? 255 : value);
}

inline PcbWheelOutput mapPcbWheels(int left, int right,
                                 PcbMotionConfig config = {}) {
  const int16_t logical_left = clampPcbWheel(left);
  const int16_t logical_right = clampPcbWheel(right);
  const int16_t b = config.invert_left ? -logical_left : logical_left;
  const int16_t a = config.invert_right ? -logical_right : logical_right;
  // A = right, GP0=A1/GP1=A2; B = left, GP2=B1/GP3=B2.
  const uint8_t directions = static_cast<uint8_t>(
      (a > 0 ? 0x01 : a < 0 ? 0x02 : 0) |
      (b > 0 ? 0x04 : b < 0 ? 0x08 : 0));
  return {logical_left, logical_right,
          static_cast<uint8_t>(b < 0 ? -b : b),
          static_cast<uint8_t>(a < 0 ? -a : a), directions};
}

// Boundary to hardware: tests exercise the real safety controller with a bus fixture.
class PcbMotionIo {
 public:
  virtual ~PcbMotionIo() = default;
  virtual bool beginPwm() = 0;
  virtual void pwm(uint8_t left, uint8_t right) = 0;
  // Return the Wire endTransmission result (0 = acknowledged).
  virtual uint8_t writeRegister(uint8_t reg, uint8_t value) = 0;
};

class PcbMotionController {
 public:
  explicit PcbMotionController(PcbMotionIo &io) : io_(io) {}

  bool begin(PcbMotionConfig config = {}) {
    status_ = {};
    command_active_ = false;
    config_ = config;
    io_.pwm(0, 0);
    if (!io_.beginPwm()) return fail(PcbMotionError::PwmSetup);
    io_.pwm(0, 0);
    bus_started_ = true;
    // OLAT first: even a warm reboot must not expose stale high directions/STBY.
    if (!write(kOlat, 0)) return false;
    // All eight outputs; GP5..7 remain low in every subsequent OLAT write.
    if (!write(kIodir, 0)) return false;
    status_.healthy = true;
    status_.error = PcbMotionError::None;
    return true;
  }

  bool setWheels(int left, int right, uint32_t now) {
    return applyWheels(left, right, now, kControlTimeoutMs);
  }

  // M01 visual inspection permits exactly one moving wheel for 2 seconds.
  bool setBenchWheel(int left, int right, uint32_t now) {
    if ((left == 0) == (right == 0)) return false;
    return applyWheels(left, right, now, kBenchTimeoutMs);
  }

  void stop() {
    io_.pwm(0, 0);
    status_.left = status_.right = 0;
    command_active_ = false;
    if (bus_started_) write(kOlat, 0);
    // A successful stop never clears an existing fault; only begin() may do that.
  }

  // Call regularly from the caller's loop. Timeout coasts in standby, not a fault.
  void tick(uint32_t now) {
    if (command_active_ && static_cast<uint32_t>(now - last_command_) >= timeout_ms_)
      stop();
  }

  const PcbMotionStatus &status() const { return status_; }

 private:
  static constexpr uint32_t kControlTimeoutMs = 750;
  static constexpr uint32_t kBenchTimeoutMs = 2000;
  static constexpr uint8_t kIodir = 0x00;
  static constexpr uint8_t kOlat = 0x0a;
  static constexpr uint8_t kStby = 0x10;

  bool applyWheels(int left, int right, uint32_t now, uint32_t timeoutMs) {
    if (!status_.healthy) {
      io_.pwm(0, 0);
      return false;
    }
    const auto output = mapPcbWheels(left, right, config_);
    if (output.left == 0 && output.right == 0) {
      stop();
      return status_.healthy;
    }
    // Refresh an unchanged command without pulsing PWM or STBY low. Still
    // require an MCP acknowledgement on every refresh, even at full duty.
    if (command_active_ && now - last_command_ < timeout_ms_ &&
        status_.left == output.left && status_.right == output.right) {
      if (!write(kOlat, static_cast<uint8_t>(output.directions | kStby))) return false;
      last_command_ = now;
      timeout_ms_ = timeoutMs;
      return true;
    }
    // PWM must be zero through direction changes, bus errors, and STBY enable.
    io_.pwm(0, 0);
    if (!write(kOlat, output.directions)) return false;
    if (!write(kOlat, static_cast<uint8_t>(output.directions | kStby))) return false;
    io_.pwm(output.left_pwm, output.right_pwm);
    status_.left = output.left;
    status_.right = output.right;
    last_command_ = now;
    timeout_ms_ = timeoutMs;
    command_active_ = true;
    return true;
  }

  bool write(uint8_t reg, uint8_t value) {
    const uint8_t error = io_.writeRegister(reg, value);
    if (error == 0) return true;
    status_.i2c_error = error;
    return fail(PcbMotionError::I2c);
  }

  bool fail(PcbMotionError error) {
    io_.pwm(0, 0); // Independent of I2C: always remove PWM immediately.
    status_.healthy = false;
    status_.error = error;
    status_.left = status_.right = 0;
    command_active_ = false;
    // Best effort STBY low. A failed bus cannot guarantee the remote pin state.
    if (bus_started_) io_.writeRegister(kOlat, 0);
    return false;
  }

  PcbMotionIo &io_;
  PcbMotionConfig config_;
  PcbMotionStatus status_;
  uint32_t last_command_ = 0;
  uint32_t timeout_ms_ = kControlTimeoutMs;
  bool command_active_ = false;
  bool bus_started_ = false;
};

struct StageWheels { int16_t left; int16_t right; };

// Explicitly enabled, one-shot bench demonstration: wait 5s, forward 2s, stop.
// begin() is intentionally non-rearming. A new boot/object is needed for a new demo.
class StageSequence {
 public:
  static constexpr uint32_t kCountdownMs = 5000;
  static constexpr uint32_t kDriveMs = 2000;

  void begin(uint32_t now, bool enabled, int duty = 80) {
    if (started_) return;
    started_ = true;
    started_at_ = now;
    duty_ = clampPcbWheel(duty < 0 ? 0 : duty);
    phase_ = enabled ? Phase::Countdown : Phase::Done;
  }

  StageWheels update(uint32_t now, bool healthy) {
    if (phase_ == Phase::Idle || phase_ == Phase::Done || phase_ == Phase::Fault)
      return {0, 0};
    if (!healthy) {
      phase_ = Phase::Fault;
      return {0, 0};
    }
    const uint32_t elapsed = now - started_at_;
    if (elapsed >= kCountdownMs + kDriveMs) phase_ = Phase::Done;
    else if (elapsed >= kCountdownMs) phase_ = Phase::Forward;
    if (phase_ == Phase::Forward) return {duty_, duty_};
    return {0, 0};
  }

  bool done() const { return phase_ == Phase::Done; }
  bool fault() const { return phase_ == Phase::Fault; }
  const char *status() const {
    switch (phase_) {
      case Phase::Idle: return "MOTORS DISABLED";
      case Phase::Countdown: return "MOTORS START IN 5s";
      case Phase::Forward: return "FORWARD 2s";
      case Phase::Done: return "MOTORS STOPPED";
      case Phase::Fault: return "FAULT MOTORS STOPPED";
    }
    return "FAULT MOTORS STOPPED";
  }

 private:
  enum class Phase { Idle, Countdown, Forward, Done, Fault } phase_ = Phase::Idle;
  uint32_t started_at_ = 0;
  int16_t duty_ = 0;
  bool started_ = false;
};

inline const char *pcbMotionErrorName(PcbMotionError error) {
  switch (error) {
    case PcbMotionError::None: return "OK";
    case PcbMotionError::NotInitialized: return "NOT INITIALIZED";
    case PcbMotionError::PwmSetup: return "PWM SETUP";
    case PcbMotionError::I2c: return "MCP23008 I2C";
  }
  return "UNKNOWN";
}

} // namespace cybertrack
