#include "logs.h"

#include <stdarg.h>
#include <time.h>

#include "config.h"

namespace logs {

// Не LINE_MAX: это имя уже занято макросом newlib <limits.h>.
static const size_t LOG_LINE_MAX = 120;
static char s_ring[LOGS_CAPACITY][LOG_LINE_MAX];
static size_t s_head = 0;   // следующий индекс для записи
static size_t s_count = 0;

static void timestamp(char* out, size_t outLen) {
  time_t now = time(nullptr);
  if (now > 1600000000) {  // время синхронизировано по NTP
    struct tm tmv;
    localtime_r(&now, &tmv);
    snprintf(out, outLen, "%02d:%02d:%02d", tmv.tm_hour, tmv.tm_min, tmv.tm_sec);
  } else {
    uint32_t s = millis() / 1000;
    snprintf(out, outLen, "+%02u:%02u:%02u", (unsigned)(s / 3600), (unsigned)((s / 60) % 60), (unsigned)(s % 60));
  }
}

void add(const char* fmt, ...) {
  char msg[LOG_LINE_MAX - 16];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);

  char ts[12];
  timestamp(ts, sizeof(ts));

  char* dst = s_ring[s_head];
  snprintf(dst, LOG_LINE_MAX, "[%s] %s", ts, msg);
  s_head = (s_head + 1) % LOGS_CAPACITY;
  if (s_count < LOGS_CAPACITY) s_count++;

  Serial.println(dst);
}

size_t count() { return s_count; }

String line(size_t index) {
  if (index >= s_count) return String();
  size_t start = (s_head + LOGS_CAPACITY - s_count) % LOGS_CAPACITY;
  return String(s_ring[(start + index) % LOGS_CAPACITY]);
}

}  // namespace logs
