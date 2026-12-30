#include <cassert>
#include <string>
#include "../Flight/settings.h"
#include "../Flight/motion.h"
#include "../Flight/adsb_config.h"
#include "../Flight/wind.h"

static void testFlightLabel() {
  Settings s;
  s.traffic = Traffic::Both;
  auto check = [&](const char *origin, const char *destination, Estimate estimate,
                   const char *label) {
    assert(!strcmp(flightLabel(s, origin, destination, estimate), label));
  };
  check("MFR", "SFO", Estimate::None, "ARR");
  check("KSFO", "LHR", Estimate::None, "DEP");
  check("SFO", "SEA", Estimate::Inbound, "DEP");
  check("", "", Estimate::Inbound, "ARR");
  check("", "", Estimate::Outbound, "DEP");
  check("", "", Estimate::None, "---");
  check("SFO", "KSFO", Estimate::None, "---");
  check("LAX", "OAK", Estimate::None, "---");
  assert(!strcmp(modeName(s.traffic), "BOTH"));
  strcpy(s.label, "LHR");
  strcpy(s.station, "EGLL");
  check("SFO", "EGLL", Estimate::None, "ARR");
  check("LHR", "SFO", Estimate::None, "DEP");
  s.traffic = Traffic::Nearby;
  check("LHR", "SFO", Estimate::None, "ALL");
  s.traffic = Traffic::Arrivals;
  check("SFO", "LHR", Estimate::None, "ARR");
  s.traffic = Traffic::Departures;
  check("LHR", "SFO", Estimate::None, "DEP");
}

static void testMotion() {
  DistanceHistory history;
  constexpr auto none = Estimate::None, in = Estimate::Inbound, out = Estimate::Outbound;
  assert(!strcmp(estimateName(in), "ARR") && !strcmp(estimateName(out), "DEP"));
  const uint32_t a = aircraftKey("Abc123"), b = aircraftKey("def123");
  assert(a && a == aircraftKey("abc123") && b && a != b);
  assert(!aircraftKey(nullptr) && !aircraftKey("XYZ") && !aircraftKey("abcdefg"));
  assert(history.observe(a, 1000, 5) == none);
  assert(history.observe(b, 1000, 1) == none);
  assert(history.observe(a, 3000, 4.9) == none);
  assert(history.observe(b, 3000, 1.1) == none);
  assert(history.observe(a, 3000, 4.8) == none);
  assert(history.observe(a, 5000, 4.8) == in);
  assert(history.observe(b, 5000, 1.2) == out);
  assert(history.observe(a, 4000, 5) == none);
  assert(history.observe(a, 7000, 4.9) == none);
  assert(history.observe(a, 9000, 5) == out);
  assert(history.observe(a, 21000, 5.2) == none);
  assert(history.observe(a, 23000, 5.21) == none);
  assert(history.observe(a, 25000, 5.22) == none);
  assert(history.observe(0, 26000, 3) == none);
  Settings s;
  Estimate shown = none;
  assert(selectTraffic(s, "", "", in, shown) && shown == in);
  assert(!selectTraffic(s, "", "", out, shown) && shown == none);
  assert(!selectTraffic(s, "SFO", "LAX", in, shown) && shown == none);
  assert(selectTraffic(s, "YVR", "KSFO", out, shown) && shown == none);
  s.traffic = Traffic::Departures;
  assert(!selectTraffic(s, "", "", in, shown));
  assert(selectTraffic(s, "", "", out, shown) && shown == out);
  s.traffic = Traffic::Both;
  assert(!selectTraffic(s, "", "", none, shown));
  assert(selectTraffic(s, "", "", in, shown) && shown == in);
  assert(selectTraffic(s, "", "", out, shown) && shown == out);
  assert(!selectTraffic(s, "LAX", "OAK", in, shown) && shown == none);
  s.traffic = Traffic::Nearby;
  assert(selectTraffic(s, "", "", out, shown) && shown == none);
}

static void testConflictingRoutes() {
  Settings s;
  s.traffic = Traffic::Both;
  DistanceHistory h;
  bool strong = false;
  // QXE2147 was shown as SFO-LAX while approaching SFO. Replay the
  // measured positions with constant altitude to test distance alone.
  const double trace[][2] = {{37.6030, -122.3376}, {37.6035, -122.3388}, {37.6040, -122.3401},
                             {37.6046, -122.3416}, {37.6052, -122.3428}, {37.6057, -122.3441},
                             {37.6063, -122.3455}, {37.6068, -122.3466}, {37.6074, -122.3480},
                             {37.6079, -122.3494}, {37.6086, -122.3509}, {37.6092, -122.3522},
                             {37.6097, -122.3535}, {37.6103, -122.3549}};
  int64_t t = 1000;
  for (auto &pos : trace) {
    auto trend = h.observe(1, t, haversine_nm(s.lat, s.lon, pos[0], pos[1]), 1000, &strong);
    assert(!routeConflict(s, "DXB", "SFO", trend, strong));
    assert(!routeConflict(s, "GEG", "PDX", trend, strong));
    if (t < 13000)
      assert(!routeConflict(s, "SFO", "LAX", trend, strong));
    if (t >= 15000)
      assert(routeConflict(s, "SFO", "LAX", trend, strong));
    t += 2000;
  }
  Estimate trend = Estimate::None;
  for (int i = 0; i < 4; i++) {
    trend = h.observe(2, 1000 + i * 2000, 2.3f - i * .08f, 900 - i * 25, &strong);
    assert(routeConflict(s, "KSFO", "LAX", trend, strong) == (i == 3));
  }
  Estimate shown = Estimate::None;
  assert(selectTraffic(s, "", "", trend, shown));
  assert(!strcmp(flightLabel(s, "", "", shown), "ARR"));
  s.traffic = Traffic::Departures;
  assert(!selectTraffic(s, "", "", trend, shown));
  for (int i = 0; i < 4; i++)
    trend = h.observe(3, 1000 + i * 2000, 1.f + i * .1f, 500 + i * 100, &strong);
  assert(routeConflict(s, "SEA", "KSFO", trend, strong));
  assert(!routeConflict(s, "SFO", "SEA", trend, strong));
  s.traffic = Traffic::Nearby;
  assert(!routeConflict(s, "SEA", "KSFO", trend, strong));
  s.traffic = Traffic::Both;
  for (int i = 0; i < 10; i++) {
    // Climbing departure turns toward the airport.
    trend = h.observe(4, 1000 + i * 2000, 3.f - i * .1f, 500 + i * 100, &strong);
    assert(!routeConflict(s, "SFO", "LAX", trend, strong));
  }
  h.observe(1, 60000, 1.f, 0, &strong);
  assert(!strong);
}

int main() {
  testConflictingRoutes();
  testFlightLabel();
  testMotion();
  Settings s;
  auto apply = [&](std::string text) { return parseSettings(text.data(), s); };
  assert(!strcmp(s.label, "SFO") && !strcmp(s.station, "KSFO") && !s.ssid[0]);
  assert(s.traffic == Traffic::Arrivals);
  assert(matchesTraffic(s, "LAX", "SFO") && matchesTraffic(s, "EGLL", "KSFO"));
  assert(!matchesTraffic(s, "SFO", "SIN") && !matchesTraffic(s, "LAX", "OAK"));
  assert(!matchesTraffic(s, "", ""));
  LegacySettings old;
  strcpy(old.ssid, "AB");
  upgrade(s, old);
  assert(validSettings(s) && s.traffic == Traffic::Arrivals && !strcmp(s.ssid, "AB"));
  assert(apply("37.6213 -122.379 SFO KSFO DEP"));
  assert(matchesTraffic(s, "KSFO", "RJTT") && !matchesTraffic(s, "LHR", "SFO"));
  assert(apply("37.6213 -122.379 SFO KSFO BOTH"));
  assert(matchesTraffic(s, "SFO", "LAX") && matchesTraffic(s, "LHR", "SFO"));
  assert(!matchesTraffic(s, "LAX", "OAK") && !matchesTraffic(s, "", ""));
  assert(!apply("0 0 HOME - ARR") && !apply("0 0 SFO KSFO BAD"));
  assert(apply("37.6213 -122.379 SFO KSFO ALL") && matchesTraffic(s, "", ""));
  strcpy(old.label, "HOME");
  old.station[0] = 0;
  upgrade(s, old);
  assert(s.traffic == Traffic::Nearby && matchesTraffic(s, "LHR", "SFO"));
  s = Settings{};
  assert(haversine_nm(s.lat, s.lon, 37.62, -122.38) < 0.1);
  assert(!apply("0 0 HOME - ALL"));
  assert(apply("51.47 -0.46 LHR EGLL ARR 4142 -"));
  assert(!strcmp(s.station, "EGLL") && !s.pass[0]);
  assert(apply("-33.88 151.21 HOME - ALL"));
  assert(!strcmp(s.ssid, "AB") && s.lat < 0 && s.lon > 0 && !s.station[0]);
  for (auto bad :
       {"91 20 ABC - ARR", "0 -181 ABC - ARR", "nan 0 ABC - ARR", "0 inf ABC - ARR",
        "0 0 ABCDE - ARR", "0 0 ABC !XYZ ARR", "0 0 ABC - ARR 41", "0 0 ABC - ARR FF00 -",
        "0 0 ABC - ARR ZZ -", "0 0 ABC - ARR 41 12", "0 0 ABC - ARR 41 - extra"})
    assert(!apply(bad));
  assert(s.lat == -33.88 && !strcmp(s.ssid, "AB"));
  assert(apply("0 0 HOME - ALL " + std::string(64, '4') + " " + std::string(126, '5')));
  assert(!apply("0 0 HOME - ALL " + std::string(66, '4') + " -"));
  assert(!apply("0 0 HOME - ALL 41 " + std::string(128, '5')));
  assert(haversine_nm(0, 179.99, 0, -179.99) < 2);
  assert(wind_is_fresh(100, 5500) && !wind_is_fresh(100, 5501));
}
