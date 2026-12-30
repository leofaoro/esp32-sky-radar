#pragma once
#include <math.h>
static const char *ROUTE_API_BASE = "https://api.adsbdb.com/v0/callsign/";
static const float LOCAL_RADIUS_NM = 6.0f;
static const unsigned long POLL_INTERVAL_MS = 2000;
static const int HTTP_TIMEOUT_MS = 5000;
static inline double haversine_nm(double la1, double lo1, double la2, double lo2) {
  const double R = 3440.065;
  double p1 = la1 * 3.141592653589793 / 180.0, p2 = la2 * 3.141592653589793 / 180.0;
  double dp = (la2 - la1) * 3.141592653589793 / 180.0, dl = (lo2 - lo1) * 3.141592653589793 / 180.0;
  double a = sin(dp / 2) * sin(dp / 2) + cos(p1) * cos(p2) * sin(dl / 2) * sin(dl / 2);
  return 2 * R * asin(sqrt(a < 1 ? a : 1));
}
static inline const char *airline_from_callsign_net(const char *cs) {
  if (!cs || strlen(cs) < 3)
    return "";
  char k[4] = {cs[0], cs[1], cs[2], 0};
  struct {
    const char *k;
    const char *v;
  } m[] = {{"UAL", "United Airlines"},
           {"DAL", "Delta Air Lines"},
           {"AAL", "American Airlines"},
           {"BAW", "British Airways"},
           {"DLH", "Lufthansa"},
           {"AFR", "Air France"},
           {"JAL", "Japan Airlines"},
           {"ANA", "ANA"},
           {"SWA", "Southwest Airlines"},
           {"ASA", "Alaska Airlines"},
           {"NKS", "Spirit Airlines"},
           {"JBU", "JetBlue"},
           {"SKW", "SkyWest"},
           {"FFT", "Frontier Airlines"},
           {"HAL", "Hawaiian Airlines"}};
  for (auto &e : m)
    if (!strcmp(k, e.k))
      return e.v;
  return "";
}
static inline void sanitize_callsign_net(char *s) {
  char *w = s;
  for (char *r = s; *r; ++r)
    if ((*r >= 'A' && *r <= 'Z') || (*r >= 'a' && *r <= 'z') || (*r >= '0' && *r <= '9'))
      *w++ = *r;
  *w = 0;
}
