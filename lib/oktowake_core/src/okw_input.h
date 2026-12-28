#pragma once
#include <stdint.h>

namespace okw {

// "Picked up" detector. Feed raw accelerometer samples in g (~20 Hz).
// Fires once when handling starts, then must see the board settle (quiet for
// MOTION_QUIET_MS with tilt under MOTION_REARM_DEG) before it can fire again.
// The resting position adapts slowly, so a board set down at a new angle
// stops counting as "tilted" after a few seconds instead of forever.
class MotionDetector {
 public:
  // Returns true exactly once at the start of each pick-up.
  bool feed(float x, float y, float z, uint32_t ms);
  bool active() const { return active_; }   // tilted or shaken right now
  bool moving() const { return moving_; }   // being moved at all (keeps the clock up in hand)
  bool armed() const { return armed_; }
  float tilt() const { return tilt_; }
  int jolts() const { return jolts_; }

 private:
  bool init_ = false, armed_ = false, active_ = false, moving_ = false;
  uint32_t startMs_ = 0, lastMs_ = 0, quietSince_ = 0;
  float fx_ = 0, fy_ = 0, fz_ = 0;   // fast-smoothed direction
  float sx_ = 0, sy_ = 0, sz_ = 0;   // slow-smoothed resting direction
  float px_ = 0, py_ = 0, pz_ = 0;   // previous raw sample
  uint8_t hist_ = 0;                 // jolt history bits (last 8 samples)
  uint8_t moveHist_ = 0;             // small-movement history bits
  float tilt_ = 0;
  int jolts_ = 0;
};

// Turns raw touch-controller reads into taps and long presses, ignoring
// one-off glitches and stuck readings.
class TouchTracker {
 public:
  enum class Event : uint8_t { None, Tap, LongPress };
  // fingers: value read from the controller (<= 0 means none or a failed read)
  Event feed(int fingers, int x, int y, uint32_t ms);
  int x() const { return x_; }
  int y() const { return y_; }
  bool pressing() const { return pressing_ && !stuck_; }   // a stuck reading doesn't count (it would block sleep)
  bool stuck() const { return pressing_ && stuck_; }       // the chip has reported a finger for over TOUCH_STUCK_MS

 private:
  int seen_ = 0;               // consecutive reads with a finger
  bool pressing_ = false, longFired_ = false, stuck_ = false;
  uint32_t pressStart_ = 0, lastSeen_ = 0;
  int x_ = 0, y_ = 0;
};

// When to run the setup hotspot.
class NetPolicy {
 public:
  // Returns whether the hotspot should be on now.
  bool wantAP(bool hasSsid, bool connected, uint32_t ms);
 private:
  bool ap_ = false;
  bool wasUp_ = false, wasDown_ = false;
  uint32_t upSince_ = 0, downSince_ = 0;
};

}  // namespace okw
