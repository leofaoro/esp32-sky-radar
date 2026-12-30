#include <cassert>
#include <string>
#include "../Flight/settings.h"
#include "../Flight/adsb_config.h"
#include "../Flight/wind.h"

int main() {
  Settings s;
  auto apply = [&](std::string text) { return parseSettings(text.data(), s); };
  assert(!strcmp(s.label, "SFO") && !strcmp(s.station, "KSFO") && !s.ssid[0]);
  assert(haversine_nm(s.lat, s.lon, 37.62, -122.38) < 0.1);
  assert(!apply("0 0 HOME -"));
  assert(apply("51.47 -0.46 LHR EGLL 4142 -"));
  assert(!strcmp(s.station, "EGLL") && !s.pass[0]);
  assert(apply("-33.88 151.21 HOME -"));
  assert(!strcmp(s.ssid, "AB") && s.lat < 0 && s.lon > 0 && !s.station[0]);
  for (auto bad : {"91 20 ABC -", "0 -181 ABC -", "nan 0 ABC -", "0 inf ABC -", "0 0 ABCDE -",
                   "0 0 ABC !XYZ", "0 0 ABC - 41", "0 0 ABC - FF00 -", "0 0 ABC - ZZ -",
                   "0 0 ABC - 41 12", "0 0 ABC - 41 - extra"})
    assert(!apply(bad));
  assert(s.lat == -33.88 && !strcmp(s.ssid, "AB"));
  assert(apply("0 0 HOME - " + std::string(64, '4') + " " + std::string(126, '5')));
  assert(!apply("0 0 HOME - " + std::string(66, '4') + " -"));
  assert(!apply("0 0 HOME - 41 " + std::string(128, '5')));
  assert(haversine_nm(0, 179.99, 0, -179.99) < 2);
  assert(wind_is_fresh(100, 5500) && !wind_is_fresh(100, 5501));
}
