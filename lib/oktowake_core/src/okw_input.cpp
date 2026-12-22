#include "okw_input.h"
#include "okw_config.h"
#include "okw_types.h"
#include <math.h>

namespace okw {

static float alphaFor(float dtMs, float tauMs) { return 1.0f - expf(-dtMs / tauMs); }

bool MotionDetector::feed(float x, float y, float z, uint32_t ms) {
  if (!init_) {
    init_ = true;
    startMs_ = lastMs_ = quietSince_ = ms;
    fx_ = sx_ = px_ = x; fy_ = sy_ = py_ = y; fz_ = sz_ = pz_ = z;
    return false;
  }
  float dt = (float)(uint32_t)(ms - lastMs_);
  if (dt <= 0) dt = 1;
  if (dt > 1000) dt = 1000;
  lastMs_ = ms;

  float af = alphaFor(dt, MOTION_FAST_TAU_MS), as = alphaFor(dt, MOTION_SLOW_TAU_MS);
  fx_ += af * (x - fx_); fy_ += af * (y - fy_); fz_ += af * (z - fz_);
  sx_ += as * (x - sx_); sy_ += as * (y - sy_); sz_ += as * (z - sz_);

  float nf = sqrtf(fx_ * fx_ + fy_ * fy_ + fz_ * fz_), ns = sqrtf(sx_ * sx_ + sy_ * sy_ + sz_ * sz_);
  float c = (nf > 1e-3f && ns > 1e-3f) ? (fx_ * sx_ + fy_ * sy_ + fz_ * sz_) / (nf * ns) : 1.0f;
  if (c > 1) c = 1;
  if (c < -1) c = -1;
  tilt_ = acosf(c) * 57.29578f;

  float d = sqrtf((x - px_) * (x - px_) + (y - py_) * (y - py_) + (z - pz_) * (z - pz_));
  px_ = x; py_ = y; pz_ = z;
  hist_ = (uint8_t)((hist_ << 1) | (d > MOTION_JOLT_G ? 1 : 0));
  jolts_ = __builtin_popcount(hist_);
  moveHist_ = (uint8_t)((moveHist_ << 1) | (d > MOTION_MOVE_G ? 1 : 0));
  moving_ = __builtin_popcount(moveHist_) >= 2;

  active_ = tilt_ > MOTION_TILT_DEG || jolts_ >= MOTION_JOLT_SAMPLES;

  bool quiet = tilt_ < MOTION_REARM_DEG && jolts_ == 0;
  if (!quiet) quietSince_ = ms;
  if ((uint32_t)(ms - startMs_) < MOTION_BOOT_SETTLE_MS) { quietSince_ = ms; return false; }
  if (!armed_ && quiet && (uint32_t)(ms - quietSince_) >= MOTION_QUIET_MS) armed_ = true;

  if (armed_ && active_) {
    armed_ = false;
    return true;
  }
  return false;
}

TouchTracker::Event TouchTracker::feed(int fingers, int x, int y, uint32_t ms) {
  bool valid = fingers >= 1 && fingers <= 2 && x >= 0 && x < SCREEN_W && y >= 0 && y < SCREEN_H;
  if (valid) {
    seen_++;
    if (seen_ < TOUCH_CONFIRM_READS) return Event::None;
    lastSeen_ = ms;
    if (!pressing_) {
      pressing_ = true; longFired_ = false; stuck_ = false;
      pressStart_ = ms; x_ = x; y_ = y;
    }
    uint32_t held = ms - pressStart_;
    if (held >= TOUCH_STUCK_MS) stuck_ = true;
    if (!longFired_ && !stuck_ && held >= LONG_PRESS_MS) {
      longFired_ = true;
      return Event::LongPress;
    }
    return Event::None;
  }
  seen_ = 0;
  if (pressing_ && (uint32_t)(ms - lastSeen_) > TOUCH_RELEASE_MS) {
    pressing_ = false;
    if (!longFired_ && !stuck_ && (uint32_t)(lastSeen_ - pressStart_) < TOUCH_TAP_MAX_MS) return Event::Tap;
  }
  return Event::None;
}

bool NetPolicy::wantAP(bool hasSsid, bool connected, uint32_t ms) {
  if (!hasSsid) { ap_ = true; return ap_; }
  if (connected) {
    wasDown_ = false;
    if (!wasUp_) { wasUp_ = true; upSince_ = ms; }
    if (ap_ && (uint32_t)(ms - upSince_) >= AP_OFF_AFTER_UP_MS) ap_ = false;
  } else {
    wasUp_ = false;
    if (!wasDown_) { wasDown_ = true; downSince_ = ms; }
    if (!ap_ && (uint32_t)(ms - downSince_) >= AP_AFTER_DOWN_MS) ap_ = true;
  }
  return ap_;
}

}  // namespace okw
