#pragma once
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct LegacySettings {
  double lat = 37.6213, lon = -122.3790;
  char label[5] = "SFO", station[5] = "KSFO";
  char ssid[33] = {}, pass[64] = {};
};

enum class Traffic : unsigned char { Arrivals, Departures, Both, Nearby };
struct Settings : LegacySettings {
  Traffic traffic = Traffic::Arrivals;
};

static bool isPoint(const LegacySettings &s) {
  return !strncmp(s.label, "HOME", sizeof s.label) && !s.station[0];
}
static void upgrade(Settings &s, const LegacySettings &old) {
  static_cast<LegacySettings &>(s) = old;
  s.traffic = isPoint(old) ? Traffic::Nearby : Traffic::Arrivals;
}
static const char *modeName(Traffic mode) {
  switch (mode) {
  case Traffic::Arrivals:
    return "ARR";
  case Traffic::Departures:
    return "DEP";
  case Traffic::Both:
    return "BOTH";
  case Traffic::Nearby:
    return "ALL";
  }
  return "";
}
static bool matchesAirport(const Settings &s, const char *code) {
  return code[0] && (!strcmp(code, s.label) || !strcmp(code, s.station));
}
static bool matchesTraffic(const Settings &s, const char *origin, const char *destination) {
  switch (s.traffic) {
  case Traffic::Arrivals:
    return matchesAirport(s, destination);
  case Traffic::Departures:
    return matchesAirport(s, origin);
  case Traffic::Both:
    return matchesAirport(s, origin) || matchesAirport(s, destination);
  case Traffic::Nearby:
    return true;
  }
  return false;
}

static bool validCodeField(const char *s, size_t minLength) {
  size_t n = strnlen(s, 5);
  return n >= minLength && n <= 4 && strspn(s, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789") == n;
}

static bool validSettings(const Settings &s) {
  return isfinite(s.lat) && fabs(s.lat) <= 90 && isfinite(s.lon) && fabs(s.lon) <= 180 &&
         validCodeField(s.label, 3) && (!s.station[0] || validCodeField(s.station, 4)) &&
         modeName(s.traffic)[0] && (!isPoint(s) || s.traffic == Traffic::Nearby) && s.ssid[0] &&
         strnlen(s.ssid, 33) <= 32 && strnlen(s.pass, 64) <= 63 &&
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

// SET lat lon label station|- mode [hexSSID hexPassword|-]. Keep existing Wi-Fi if omitted.
static bool parseSettings(char *args, Settings &current) {
  char *parts[8], *state = nullptr;
  int count = 0;
  for (char *p = strtok_r(args, " ", &state); p && count < 8; p = strtok_r(nullptr, " ", &state))
    parts[count++] = p;
  if (count != 5 && count != 7)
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
  if (!strcmp(parts[4], "ARR"))
    next.traffic = Traffic::Arrivals;
  else if (!strcmp(parts[4], "DEP"))
    next.traffic = Traffic::Departures;
  else if (!strcmp(parts[4], "BOTH"))
    next.traffic = Traffic::Both;
  else if (!strcmp(parts[4], "ALL"))
    next.traffic = Traffic::Nearby;
  else
    return false;
  if (count == 7) {
    if (!decodeField(parts[5], next.ssid, sizeof next.ssid))
      return false;
    if (!strcmp(parts[6], "-"))
      memset(next.pass, 0, sizeof next.pass);
    else if (!decodeField(parts[6], next.pass, sizeof next.pass))
      return false;
  }
  if (!validSettings(next))
    return false;
  current = next;
  return true;
}
