#include "olog.h"
#include <stdarg.h>
#include <time.h>

static const size_t RING = 24 * 1024;
static char *ring = nullptr;
static size_t head = 0;
static bool wrapped = false;

void logInit() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);   // as in Waveshare's examples: never block on a host that isn't reading
  ring = (char *)ps_malloc(RING);
  if (!ring) ring = (char *)malloc(RING);
}

static void put(const char *s, size_t n) {
  Serial.write((const uint8_t *)s, n);
  if (!ring) return;
  for (size_t i = 0; i < n; i++) {
    ring[head++] = s[i];
    if (head == RING) { head = 0; wrapped = true; }
  }
}

void logf(const char *fmt, ...) {
  char line[320];
  uint32_t ms = millis();
  int n = 0;
  time_t now = time(nullptr);
  if (now > 1735689600) {
    struct tm lt;
    localtime_r(&now, &lt);
    n = snprintf(line, sizeof line, "%7lu.%03lu %02d:%02d:%02d ", (unsigned long)(ms / 1000), (unsigned long)(ms % 1000),
                 lt.tm_hour, lt.tm_min, lt.tm_sec);
  } else {
    n = snprintf(line, sizeof line, "%7lu.%03lu --:--:-- ", (unsigned long)(ms / 1000), (unsigned long)(ms % 1000));
  }
  va_list ap;
  va_start(ap, fmt);
  int m = vsnprintf(line + n, sizeof line - n - 2, fmt, ap);
  va_end(ap);
  if (m < 0) m = 0;
  n += m;
  if (n > (int)sizeof line - 2) n = sizeof line - 2;
  while (n > 0 && line[n - 1] == '\n') n--;
  line[n++] = '\n';
  put(line, n);
}

String logDump() {
  String out;
  if (!ring) return out;
  out.reserve(RING + 1);
  if (wrapped) out.concat(ring + head, RING - head);
  out.concat(ring, head);
  return out;
}
