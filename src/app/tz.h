// tz.h — fuso horário com a hora de verão da UE (comum às apps).
#pragma once
#include <stdint.h>
#include <time.h>

namespace tz {

// Último domingo de um mês (dia do mês).
inline int lastSunday(int year, int month) {
  struct tm t = {};
  t.tm_year = year - 1900;
  t.tm_mon = month;  // mês seguinte, dia 0 = último dia deste
  t.tm_mday = 0;
  t.tm_hour = 12;
  time_t tt = mktime(&t);
  struct tm r;
  gmtime_r(&tt, &r);
  return r.tm_mday - r.tm_wday;
}

// UE: de último domingo de Março 01:00 UTC a último domingo de Outubro 01:00 UTC.
inline int16_t offsetMin(int16_t tzMin, bool euDst, uint32_t epoch) {
  if (!euDst || !epoch) return tzMin;
  time_t t = time_t(epoch);
  struct tm u;
  gmtime_r(&t, &u);
  const int y = u.tm_year + 1900;
  struct tm s = {}, f = {};
  s.tm_year = f.tm_year = y - 1900;
  s.tm_mon = 2;
  s.tm_mday = lastSunday(y, 2);
  f.tm_mon = 9;
  f.tm_mday = lastSunday(y, 9);
  s.tm_hour = f.tm_hour = 1;
  // mktime usa a hora local; sem TZ definido no ESP32 é UTC.
  time_t start = mktime(&s), end = mktime(&f);
  return t >= start && t < end ? int16_t(tzMin + 60) : tzMin;
}

}  // namespace tz
