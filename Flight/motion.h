#pragma once
#include "settings.h"
#include <stdint.h>

enum class Estimate : uint8_t { None, Inbound, Outbound };

static const char *estimateName(Estimate value) {
  return value == Estimate::Inbound ? "ARR" : value == Estimate::Outbound ? "DEP" : "none";
}

// In airport traffic mode the badge describes the aircraft, not the filter.
static const char *flightLabel(const Settings &s, const char *origin, const char *destination,
                               Estimate estimate) {
  if (s.traffic != Traffic::Both)
    return modeName(s.traffic);
  if (!origin[0] && !destination[0])
    return estimate == Estimate::None ? "---" : estimateName(estimate);
  const bool arriving = matchesAirport(s, destination);
  const bool departing = matchesAirport(s, origin);
  if (arriving == departing)
    return "---";
  return arriving ? "ARR" : "DEP";
}

// Use the transponder address rather than the displayed flight number for continuity.
static uint32_t aircraftKey(const char *hex) {
  if (!hex || strlen(hex) != 6 || strspn(hex, "0123456789abcdefABCDEF") != 6)
    return 0;
  return strtoul(hex, nullptr, 16);
}

class DistanceHistory {
  struct Track {
    int64_t time;
    uint32_t key;
    float distance;
    float previousStep;
    Estimate estimate;
  };
  Track tracks[128] = {};

public:
  Estimate observe(uint32_t key, int64_t timestamp, float distance) {
    if (!key || timestamp <= 0 || !isfinite(distance) || distance < 0)
      return Estimate::None;
    Track *slot = tracks;
    for (auto &track : tracks) {
      if (track.key == key) {
        slot = &track;
        break;
      }
      if (track.time < slot->time)
        slot = &track;
    }
    auto &t = *slot;
    if (t.key != key || timestamp - t.time > 10000) {
      t = {timestamp, key, distance, 0, Estimate::None};
      return Estimate::None;
    }
    // Position age can repeat or fluctuate slightly between feed snapshots.
    if (timestamp < t.time)
      return Estimate::None;
    if (timestamp - t.time < 750)
      return t.estimate;
    const float step = distance - t.distance;
    t.estimate = Estimate::None;
    if (fabsf(step + t.previousStep) >= 0.06f) {
      if (step < -0.01f && t.previousStep < -0.01f)
        t.estimate = Estimate::Inbound;
      if (step > 0.01f && t.previousStep > 0.01f)
        t.estimate = Estimate::Outbound;
    }
    t.previousStep = step;
    t.distance = distance;
    t.time = timestamp;
    return t.estimate;
  }
};

// Even a conflicting route takes precedence over the distance estimate.
static bool selectTraffic(const Settings &s, const char *origin, const char *destination,
                          Estimate trend, Estimate &shown) {
  shown = Estimate::None;
  if (s.traffic == Traffic::Nearby || origin[0] || destination[0])
    return matchesTraffic(s, origin, destination);
  if (trend == Estimate::None || (s.traffic == Traffic::Arrivals && trend != Estimate::Inbound) ||
      (s.traffic == Traffic::Departures && trend != Estimate::Outbound))
    return false;
  shown = trend;
  return true;
}
