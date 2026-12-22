#include "okw_schedule.h"
#include "okw_config.h"

namespace okw {

int wakeMinuteFor(const Settings &s, int wday) {
  return (wday == 0 || wday == 6) ? s.wakeWe : s.wakeWd;
}

time_t localTimeOnDay(time_t ref, int dayOffset, int minuteOfDay, int *wdayOut) {
  struct tm t;
  localtime_r(&ref, &t);
  // First normalise the date at noon (safe from DST jumps) to learn its weekday.
  t.tm_mday += dayOffset;
  t.tm_hour = 12; t.tm_min = 0; t.tm_sec = 0; t.tm_isdst = -1;
  mktime(&t);
  if (wdayOut) *wdayOut = t.tm_wday;
  t.tm_hour = minuteOfDay / 60; t.tm_min = minuteOfDay % 60; t.tm_sec = 0; t.tm_isdst = -1;
  return mktime(&t);
}

static time_t wakeOnDay(time_t now, const Settings &s, int dayOffset) {
  int wday = 0;
  localTimeOnDay(now, dayOffset, 0, &wday);
  return localTimeOnDay(now, dayOffset, wakeMinuteFor(s, wday));
}

SceneInfo sceneAt(time_t now, const Settings &s, Nap &nap) {
  SceneInfo r;

  // A nap overrides the schedule.
  if (nap.active()) {
    if (now < nap.end) {
      r.scene = Scene::Night;
      time_t len = nap.end - nap.start;
      r.ring = len > 0 ? (float)(nap.end - now) / (float)len : 0.0f;
      r.nextGreen = nap.end;
      return r;
    }
    if (now < nap.end + (time_t)NAP_GREEN_MIN * 60) {
      r.scene = Scene::Wake;
      r.nextGreen = nap.end;
      return r;
    }
    nap = Nap();
  }

  // The last wake event at or before now, and the next one after now.
  time_t today = wakeOnDay(now, s, 0);
  time_t lastWake = (today <= now) ? today : wakeOnDay(now, s, -1);
  time_t nextWake = (today > now) ? today : wakeOnDay(now, s, +1);
  r.nextGreen = nextWake;

  const time_t almostStart = nextWake - (time_t)s.almost * 60;

  // Bedtime that leads into nextWake: bed time on nextWake's day if that comes
  // before the yellow starts, otherwise bed time on the day before.
  time_t bedStart = localTimeOnDay(nextWake, 0, s.bed);
  if (bedStart > almostStart) bedStart = localTimeOnDay(nextWake, -1, s.bed);

  if (now < lastWake + (time_t)s.green * 60) {
    r.scene = Scene::Wake;
  } else if (now >= almostStart) {
    r.scene = Scene::Almost;
  } else if (now >= bedStart) {
    r.scene = Scene::Night;
  } else {
    r.scene = Scene::Dark;
  }

  if ((r.scene == Scene::Night || r.scene == Scene::Almost) && s.ring > 0) {
    time_t left = nextWake - now;
    if (left <= (time_t)s.ring * 60) r.ring = (float)left / (float)(s.ring * 60);
  }
  return r;
}

}  // namespace okw
