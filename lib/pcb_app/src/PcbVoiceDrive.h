#pragma once

#include "VoiceRequest.h"

namespace cybertrack {
// Only the application loop owns the motor. Voice requests never run in the
// WebSocket task and never extend an action already in progress.
class PcbVoiceDrive {
 public:
  static constexpr uint32_t kStaggerMs = 80;
  explicit PcbVoiceDrive(bool stagger = false) : stagger_(stagger) {}
  template<class Motor>
  void update(Motor &motor, uint32_t now, bool enabled, int duty,
              const VoiceRequest &request) {
    completedId_ = 0;
    if (request.action == 'S') {
      motor.stop();
      finish(now, "STOPPED");
      return;
    }
    if (!enabled) {
      if (active_) motor.stop();
      finish(now, "VOICE READY");
      return;
    }
    if (active_) {
      // Reject speech captured during movement, even if inference finishes later.
      if (now - started_ >= duration_ || now - refreshed_ >= 750 ||
          !motor.status().healthy || (!motor.status().left && !motor.status().right)) {
        const bool timed = now - started_ >= duration_ && now - refreshed_ < 750 &&
                           motor.status().healthy && motor.status().left && motor.status().right;
        motor.stop();
        if (timed && motor.status().healthy) completedId_ = currentId_;
        finish(now, "DONE / VOICE READY");
      } else if (pendingSecond_ && now - started_ >= kStaggerMs) {
        pendingSecond_ = false;
        refreshed_ = now;
        if (!motor.setWheels(left_, right_, now)) finish(now, "MOTOR ERROR");
      } else if (now - refreshed_ >= 200) {
        refreshed_ = now;
        if (!motor.setWheels(left_, right_, now)) finish(now, "MOTOR ERROR");
      }
      return;
    }
    if (!request.action) return;
    // These timestamps all use the car's clock, including across millis() wrap.
    if (now - request.end >= 2500 || request.end - request.start > 8000 ||
        now - request.start >= now - blockedAt_) {
      status_ = "TOO LATE / REPEAT";
      return;
    }
    if (duty < 1 || duty > 255 || request.duration < 1000 ||
        request.duration > 3000 || request.duration % 1000 != 0) {
      status_ = "CHECK DUTY / COMMAND";
      return;
    }
    switch (request.action) {
      case 'F': left_ = duty; right_ = duty; status_ = "FORWARD"; break;
      case 'B': left_ = -duty; right_ = -duty; status_ = "BACK"; break;
      case 'L': left_ = -duty; right_ = duty; status_ = "LEFT"; break;
      case 'R': left_ = duty; right_ = -duty; status_ = "RIGHT"; break;
      default: return;
    }
    duration_ = request.duration;
    currentId_ = request.id;
    started_ = refreshed_ = now;
    pendingSecond_ = stagger_ && (request.action == 'F' || request.action == 'B');
    active_ = motor.setWheels(left_, pendingSecond_ ? 0 : right_, now);
    if (!active_) finish(now, "MOTOR ERROR");
  }

  const char *status() const { return status_; }
  uint32_t completedId() const { return completedId_; }
  uint32_t remaining(uint32_t now) const {
    return active_ && now - started_ < duration_ ? duration_ - (now - started_) : 0;
  }

 private:
  void finish(uint32_t now, const char *status) {
    active_ = false;
    pendingSecond_ = false;
    blockedAt_ = now;
    status_ = status;
  }
  bool active_ = false;
  bool stagger_ = false, pendingSecond_ = false;
  uint32_t currentId_ = 0, completedId_ = 0;
  int left_ = 0, right_ = 0;
  uint32_t started_ = 0, refreshed_ = 0, duration_ = 0, blockedAt_ = 0;
  const char *status_ = "VOICE READY";
};
}  // namespace cybertrack
