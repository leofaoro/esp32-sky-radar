#pragma once
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct Settings {
  double lat = 37.6213, lon = -122.3790;
  char label[5] = "SFO", station[5] = "KSFO";
  char ssid[33] = {}, pass[64] = {};
};

static bool validCodeField(const char *s, size_t minLength) {
  size_t n = strnlen(s, 5);
  return n >= minLength && n <= 4 && strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == n;
}

static bool validSettings(const Settings &s) {
  return isfinite(s.lat) && fabs(s.lat) <= 90 && isfinite(s.lon) && fabs(s.lon) <= 180 &&
         validCodeField(s.label, 3) && (!s.station[0] || validCodeField(s.station, 4)) &&
         s.ssid[0] && strnlen(s.ssid, 33) <= 32 && strnlen(s.pass, 64) <= 63 &&
         (!s.pass[0] || strlen(s.pass) >= 8);
}

static bool decodeField(const char *hex, char *out, size_t size) {
  size_t n = strlen(hex);
  if (!n || n % 2 || n / 2 >= size || strspn(hex, "0123456789abcdefABCDEF") != n)
    return false;
  memset(out, 0, size);
  for (size_t i = 0; i < n; i += 2) {
    char pair[] = {hex[i], hex[i + 1], 0};
    out[i / 2] = (char)strtol(pair, nullptr, 16);
    if (!out[i / 2])
      return false;
  }
  return true;
}

// SET lat lon label station|- [hexSSID hexPassword|-]. Keep existing Wi-Fi if omitted.
static bool parseSettings(char *args, Settings &current) {
  char *parts[7], *state = nullptr;
  int count = 0;
  for (char *p = strtok_r(args, " ", &state); p && count < 7; p = strtok_r(nullptr, " ", &state))
    parts[count++] = p;
  if (count != 4 && count != 6)
    return false;
  Settings next = current;
  char *end;
  next.lat = strtod(parts[0], &end);
  if (end == parts[0] || *end)
    return false;
  next.lon = strtod(parts[1], &end);
  if (end == parts[1] || *end || !validCodeField(parts[2], 3))
    return false;
  strcpy(next.label, parts[2]);
  if (!strcmp(parts[3], "-"))
    next.station[0] = 0;
  else if (validCodeField(parts[3], 4))
    strcpy(next.station, parts[3]);
  else
    return false;
  if (count == 6) {
    if (!decodeField(parts[4], next.ssid, sizeof next.ssid))
      return false;
    if (!strcmp(parts[5], "-"))
      memset(next.pass, 0, sizeof next.pass);
    else if (!decodeField(parts[5], next.pass, sizeof next.pass))
      return false;
  }
  if (!validSettings(next))
    return false;
  current = next;
  return true;
}
