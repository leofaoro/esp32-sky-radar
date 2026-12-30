#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const int64_t WIND_MAX_AGE_S = 90 * 60;

struct WindReport {
  int speed; /* knots, rounded, >= 0 */
  bool has_gust;
  int gust;          /* knots, valid only when has_gust */
  int64_t obs_epoch; /* seconds since epoch */
};

static inline bool wind_is_fresh(int64_t obs_epoch, int64_t now_epoch) {
  if (obs_epoch <= 0 || now_epoch <= 0)
    return false;
  if (obs_epoch > now_epoch)
    return false;
  return (now_epoch - obs_epoch) <= WIND_MAX_AGE_S;
}

/* Formats e.g. "12g23" only when a positive gust is present, otherwise
   "06" / "00"; "--" when unavailable. No units or gust text are shown when
   there is no gust. Returns false (and writes "--" if room) for invalid
   input / too-small buffer. */
static inline bool format_wind(char *out, size_t cap, bool available, int speed, bool has_gust,
                               int gust) {
  if (!out || cap == 0)
    return false;
  if (!available || speed < 0) {
    if (cap >= 3) {
      snprintf(out, cap, "--");
      return false;
    }
    out[0] = '\0';
    return false;
  }
  int w = (has_gust && gust > 0) ? snprintf(out, cap, "%02dg%02d", speed, gust)
                                 : snprintf(out, cap, "%02d", speed);
  return w >= 0 && (size_t)w < cap;
}
