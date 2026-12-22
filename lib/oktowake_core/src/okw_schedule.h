#pragma once
#include "okw_types.h"
#include "okw_settings.h"

namespace okw {

struct Nap {
  time_t start = 0, end = 0;
  bool active() const { return end != 0; }
};

struct SceneInfo {
  Scene scene = Scene::Dark;
  float ring = -1.0f;      // fraction of the ring left (1..0), or < 0 for no ring
  time_t nextGreen = 0;    // next time the light turns green (nap end or next wake)
};

// Local epoch of `minuteOfDay` on the calendar day `dayOffset` days from the
// local day containing `ref`. Uses the process time zone (TZ), so daylight
// saving is handled by the C library on both the board and the computer.
time_t localTimeOnDay(time_t ref, int dayOffset, int minuteOfDay, int *wdayOut = nullptr);

// Wake minute for a given weekday (0 = Sunday)
int wakeMinuteFor(const Settings &s, int wday);

// What should be showing at `now`. Clears the nap once it's fully over.
SceneInfo sceneAt(time_t now, const Settings &s, Nap &nap);

}  // namespace okw
