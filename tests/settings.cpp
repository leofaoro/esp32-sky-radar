#include <cassert>
#include <string>
#include "../Flight/settings.h"
#include "../Flight/adsb_config.h"
#include "../Flight/wind.h"

int main() {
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
