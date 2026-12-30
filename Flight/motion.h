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
    int64_t start;
    float altitude, startAltitude, startDistance;
    uint8_t steps;
    bool strong;
  };
  Track tracks[128] = {};

public:
  Estimate observe(uint32_t key, int64_t timestamp, float distance, float altitude = 0,
                   bool *strong = nullptr) {
    if (strong)
      *strong = false;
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
      t = {};
      t.time = t.start = timestamp;
      t.key = key;
      t.distance = t.startDistance = distance;
      t.altitude = t.startAltitude = altitude;
      return Estimate::None;
    }
    // Position age can repeat or fluctuate slightly between feed snapshots.
    if (timestamp < t.time)
      return Estimate::None;
    if (timestamp - t.time < 750) {
      if (strong)
        *strong = t.strong;
      return t.estimate;
    }
    const float step = distance - t.distance;
    t.estimate = Estimate::None;
    if (fabsf(step + t.previousStep) >= 0.06f) {
      if (step < -0.01f && t.previousStep < -0.01f)
        t.estimate = Estimate::Inbound;
      if (step > 0.01f && t.previousStep > 0.01f)
        t.estimate = Estimate::Outbound;
    }
    // Require a longer, consistent leg before contradicting a callsign lookup.
    if (fabsf(step) <= 0.01f || step * t.previousStep <= 0 || fabsf(t.previousStep) <= 0.01f) {
      t.start = t.time;
      t.startDistance = t.distance;
      t.startAltitude = t.altitude;
      t.steps = 0;
    }
    if (t.steps < 255)
      ++t.steps;
    const int64_t duration = timestamp - t.start;
    const float travel = fabsf(distance - t.startDistance);
    const float vertical = (altitude - t.startAltitude) * (step < 0 ? -1.f : 1.f);
    // Level flight needs more evidence. Never reverse a route against a
    // clear climb/descent, even when the aircraft is turning.
    t.strong = t.estimate != Estimate::None && t.steps >= 3 && duration >= 6000 &&
               travel >= 0.18f &&
               (vertical >= 50 || (duration >= 12000 && travel >= 0.45f && vertical >= -25));
    if (strong)
      *strong = t.strong;
    t.altitude = altitude;
    t.previousStep = step;
    t.distance = distance;
    t.time = timestamp;
    return t.estimate;
  }
};

// Discard the endpoints only on the current observation. Never reverse or
// invent the airport pair, or change a cache entry shared by other aircraft.
static bool routeConflict(const Settings &s, const char *origin, const char *destination,
                          Estimate trend, bool strong) {
  if (!strong || s.traffic == Traffic::Nearby || !origin[0] || !destination[0])
    return false;
  const bool arriving = matchesAirport(s, destination);
  const bool departing = matchesAirport(s, origin);
  return arriving != departing &&
         ((departing && trend == Estimate::Inbound) || (arriving && trend == Estimate::Outbound));
}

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
