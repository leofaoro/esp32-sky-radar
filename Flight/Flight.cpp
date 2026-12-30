#include <Arduino.h>
#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Fonts/FreeSansBold18pt7b.h>
#include <Fonts/FreeSansBold12pt7b.h>
#include <Fonts/FreeSans9pt7b.h>
#include <Fonts/FreeSansBold9pt7b.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#include "adsb_config.h"
#include "settings.h"
#include "motion.h"
static DistanceHistory history;
static uint32_t f_aircraftKey = 0;
static Estimate f_estimate = Estimate::None;
static Settings center;
static char feedUrl[128];
#include "wind.h"
#include <esp_heap_caps.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <Preferences.h>
#include <esp_http_client.h>
#include <esp_tls.h>
#include <esp_crt_bundle.h>
#include <cJSON.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>
#include <time.h>
#include <esp32-hal-rgb-led.h>
// Waveshare ESP32-C6-LCD-1.47 (320x172 landscape, offset y=34).
static const int TFT_SCLK = 7;
static const int TFT_MOSI = 6;
static const int TFT_CS = 14;
static const int TFT_DC = 15;
static const int TFT_RST = 21;
static const int TFT_BL = 22;
static const int WS2812_GPIO = 8;
static const uint8_t LED_AMBER_R = 20;
static const uint8_t LED_AMBER_G = 10;
static const uint8_t LED_AMBER_B = 0;
static const int SD_CS = 4;
static const uint8_t BACKLIGHT_PERCENT = 40;
static const int LCD_W = 320, LCD_H = 172, LCD_Y_OFF = 34;
static const unsigned long OFFLINE_AFTER_MS = 10000;
static const uint16_t COL_BG = 0x0062;
static const uint16_t COL_STRIP = 0x0926;
static const uint16_t COL_WHITE = 0xFFFF;
static const uint16_t COL_ICE = 0xAF1F;
static const uint16_t COL_TURQ = 0x46F9;
static const uint16_t COL_MINT = 0x56FA;
static const uint16_t COL_DIM = 0x126B;
static const uint16_t COL_WATER = 0x0086;
static const uint16_t COL_YELLOW = 0xFFE0;
static const uint16_t COL_WIND = 0xFCE8;
static const uint16_t COL_COAST = 0x4514;
static GFXcanvas16 canvas(LCD_W, LCD_H);
static char lineBuf[256];
static size_t lineLen = 0;
static unsigned long lastAnimMs = 0;
static uint8_t animPhase = 0;
static unsigned long lastValidMs = 0;
static bool haveFrame = false, dirty = true;
static bool g_wifiSetupNeeded = false;
static char f_callsign[16], f_airline[32], f_type[16], f_orig[8], f_dest[8];
static float f_alt = 0, f_speed = 0, f_dist = 0, f_localDist = 6.0f;
static int f_heading = 0, f_age = 0;
static int f_dirDeg = 0;
static bool f_dirValid = false, f_dirIsHeading = false;
static double f_lat = 0, f_lon = 0;
static bool f_hasPos = false;
static char f_status[12] = "WAITING";
struct Marker {
  uint8_t x;
  uint8_t y;
  int16_t heading;
  bool estimated;
};
struct AdsbResult; // full definition below; display frame uses markers + selected fields via
                   // globals
static Marker g_displayMarkers[128];
static int g_displayMarkerCount = 0;
static volatile int g_displayedCount = 0;
static portMUX_TYPE g_windMux = portMUX_INITIALIZER_UNLOCKED;
static WindReport g_windCache;
static bool g_windHaveCache = false;
static volatile int g_windHttpStatus = 0;
static volatile int g_windHttpErr = 0;
static volatile unsigned long g_windLastAttemptMs = 0;
static volatile bool g_windLastOk = false;
static void windSnapshot(WindReport *out, bool *have) {
  taskENTER_CRITICAL(&g_windMux);
  *out = g_windCache;
  *have = g_windHaveCache;
  taskEXIT_CRITICAL(&g_windMux);
}
static void windStore(const WindReport &r) {
  taskENTER_CRITICAL(&g_windMux);
  g_windCache = r;
  g_windHaveCache = true;
  taskEXIT_CRITICAL(&g_windMux);
}
static void spiCmd(uint8_t c) {
  digitalWrite(TFT_DC, LOW);
  SPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
  digitalWrite(TFT_CS, LOW);
  SPI.transfer(c);
  digitalWrite(TFT_CS, HIGH);
  SPI.endTransaction();
}
static void spiData(uint8_t d) {
  digitalWrite(TFT_DC, HIGH);
  SPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
  digitalWrite(TFT_CS, LOW);
  SPI.transfer(d);
  digitalWrite(TFT_CS, HIGH);
  SPI.endTransaction();
}
static void writeCmd(uint8_t c, const uint8_t *p, uint16_t n) {
  spiCmd(c);
  for (uint16_t i = 0; i < n; i++)
    spiData(p[i]);
}
static void setWindow(int x0, int y0, int x1, int y1) {
  uint8_t t[4] = {(uint8_t)(x0 >> 8), (uint8_t)x0, (uint8_t)(x1 >> 8), (uint8_t)(x1)};
  writeCmd(0x2A, t, 4);
  t[0] = uint8_t((y0 + LCD_Y_OFF) >> 8);
  t[1] = uint8_t(y0 + LCD_Y_OFF);
  t[2] = uint8_t((y1 + LCD_Y_OFF) >> 8);
  t[3] = uint8_t(y1 + LCD_Y_OFF);
  writeCmd(0x2B, t, 4);
}
static void flushCanvas() {
  setWindow(0, 0, LCD_W - 1, LCD_H - 1);
  spiCmd(0x2C);
  SPI.beginTransaction(SPISettings(40000000, MSBFIRST, SPI_MODE0));
  digitalWrite(TFT_CS, LOW);
  digitalWrite(TFT_DC, HIGH);
  SPI.writePixels(canvas.getBuffer(), LCD_W * LCD_H * 2);
  digitalWrite(TFT_CS, HIGH);
  SPI.endTransaction();
}
static void initDisplay() {
  ledcAttach(TFT_BL, 5000, 10);
  ledcWrite(TFT_BL, (int)(1023u * BACKLIGHT_PERCENT / 100u));
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
  pinMode(TFT_CS, OUTPUT);
  pinMode(TFT_DC, OUTPUT);
  pinMode(TFT_RST, OUTPUT);
  digitalWrite(TFT_CS, HIGH);
  digitalWrite(TFT_RST, LOW);
  delay(120);
  digitalWrite(TFT_RST, HIGH);
  delay(120);
  SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
  spiCmd(0x11);
  delay(120);
  const uint8_t madctl[] = {0xA0};
  writeCmd(0x36, madctl, 1); // cable left
  const uint8_t fmt[] = {0x55};
  writeCmd(0x3A, fmt, 1);
  spiCmd(0x21);
  spiCmd(0x29);
}
static void decodeUnderscores(char *s) {
  for (char *p = s; *p; ++p)
    if (*p == '_')
      *p = ' ';
}
static void beginText(const GFXfont *font, uint16_t color) {
  canvas.setFont(font);
  canvas.setTextSize(1);
  canvas.setTextWrap(false);
  canvas.setTextColor(color);
}
static int textWidth(const GFXfont *font, const char *s) {
  int16_t x1, y1;
  uint16_t w, h;
  canvas.setFont(font);
  canvas.setTextSize(1);
  canvas.setTextWrap(false);
  canvas.getTextBounds(s, 0, 0, &x1, &y1, &w, &h);
  return w;
}
// Draw with ink top at topY, truncating (hard cut) so width <= maxW. Returns fitted string in out.
static void drawFit(int x, int topY, int maxW, const GFXfont *font, uint16_t color, const char *s,
                    char *out, size_t outSize) {
  beginText(font, color);
  size_t n = strlen(s);
  if (n >= outSize)
    n = outSize - 1;
  while (n > 0 && textWidth(font, s) > maxW && n > 1) {
    char tmp[64];
    size_t m = n - 1;
    if (m >= sizeof(tmp))
      m = sizeof(tmp) - 1;
    memcpy(tmp, s, m);
    tmp[m] = 0;
    if (textWidth(font, tmp) <= maxW) {
      n = m;
      break;
    }
    n = m;
  }
  memcpy(out, s, n);
  out[n] = 0;
  int16_t bx, by;
  uint16_t bw, bh;
  canvas.getTextBounds(out, 0, 0, &bx, &by, &bw, &bh);
  canvas.setCursor(x - bx, topY - by);
  canvas.print(out);
}
static void drawCentered(int centerX, int topY, int maxW, const GFXfont *font, uint16_t color,
                         const char *s, char *out, size_t outSize) {
  beginText(font, color);
  size_t n = strlen(s);
  if (n >= outSize)
    n = outSize - 1;
  while (n > 0 && textWidth(font, s) > maxW && n > 1) {
    char tmp[64];
    size_t m = n - 1;
    if (m >= sizeof(tmp))
      m = sizeof(tmp) - 1;
    memcpy(tmp, s, m);
    tmp[m] = 0;
    if (textWidth(font, tmp) <= maxW) {
      n = m;
      break;
    }
    n = m;
  }
  memcpy(out, s, n);
  out[n] = 0;
  int16_t bx, by;
  uint16_t bw, bh;
  canvas.getTextBounds(out, 0, 0, &bx, &by, &bw, &bh);
  canvas.setCursor(centerX - (int)bw / 2 - bx, topY - by);
  canvas.print(out);
}
static void fmtComma(char *out, size_t n, long v) {
  char rev[16];
  int r = 0;
  if (v < 0) {
    *out = '-';
    out++;
    n--;
    v = -v;
  }
  char tmp[20];
  snprintf(tmp, sizeof tmp, "%ld", v);
  size_t len = strlen(tmp);
  int pos = 0;
  int commas = 0;
  for (int i = (int)len - 1; i >= 0; i--) {
    rev[r++] = tmp[i];
    if ((len - 1 - i) % 3 == 2 && i > 0)
      rev[r++] = ',';
    (void)commas;
  }
  for (int i = r - 1; i >= 0 && (size_t)pos + 1 < n; i--)
    out[pos++] = rev[i];
  out[pos] = 0;
}
static const char *compass16(int h) {
  static const char *d[] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                            "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
  h = ((h % 360) + 360) % 360;
  return d[((h * 16 + 180) / 360) % 16];
}
static void rotPt(float x, float y, float rad, int cx, int cy, int *ox, int *oy) {
  float c = cosf(rad), s = sinf(rad);
  *ox = cx + (int)lroundf(x * c - y * s);
  *oy = cy + (int)lroundf(x * s + y * c);
}
// Passenger plane from separate rotated filled triangles.
static void drawJetScaled(int cx, int cy, int heading, uint16_t color, float scale) {
  float rad = heading * 3.14159265f / 180.0f;
  auto tri = [&](float x0, float y0, float x1, float y1, float x2, float y2) {
    int ax, ay, bx, by, px, py;
    rotPt(x0 * scale, y0 * scale, rad, cx, cy, &ax, &ay);
    rotPt(x1 * scale, y1 * scale, rad, cx, cy, &bx, &by);
    rotPt(x2 * scale, y2 * scale, rad, cx, cy, &px, &py);
    canvas.fillTriangle(ax, ay, bx, by, px, py, color);
  };
  // Fuselage: 5px wide, y -18..19, plus rounded nose triangle to y -21.
  tri(-2.5f, -18, 2.5f, -18, 2.5f, 19);
  tri(-2.5f, -18, -2.5f, 19, 2.5f, 19);
  tri(-2.5f, -18, 2.5f, -18, 0, -21);
  // Swept, long, thin wings extending +/-21.
  tri(2, -2, -21, 8, 2, 6);
  tri(-2, -2, 21, 8, -2, 6);
  // Tail fins extending +/-8.
  tri(-2, 15, -8, 21, 2, 19);
  tri(2, 15, 8, 21, -2, 19);
}
static bool mapXY(double lat, double lon, int *ox, int *oy) {
  double px = 66.0 + remainder(lon - center.lon, 360.0) * 60.0 *
                         cos(center.lat * 3.141592653589793 / 180.0) * 7.6;
  double py = 56.0 - (lat - center.lat) * 60.0 * 7.6;
  int x = (int)lround(px), y = (int)lround(py);
  if (x < 0 || y < 0 || x >= 132 || y >= 112)
    return false;
  *ox = x;
  *oy = y;
  return true;
}
static void drawMap(bool includeMarkers = true) {
  canvas.fillRect(184, 4, 132, 112, COL_WATER);
  canvas.drawRect(184, 4, 132, 112, COL_COAST);
  canvas.drawFastHLine(204, 60, 93, COL_COAST);
  canvas.drawFastVLine(250, 14, 93, COL_COAST);
  for (int radius : {15, 30, 46})
    canvas.drawCircle(250, 60, radius, COL_COAST);
  canvas.setFont(nullptr);
  canvas.setTextSize(1);
  canvas.setTextColor(COL_MINT);
  canvas.setCursor(189, 9);
  canvas.print(center.label);
  char buf[8];
  int mx, my;
  canvas.drawCircle(184 + 66, 4 + 56, 3, COL_MINT);
  canvas.drawCircle(184 + 66, 4 + 56, 1, COL_MINT);
  drawCentered(184 + 122, 6, 24, &FreeSansBold9pt7b, COL_WHITE, "N", buf, sizeof buf);
  if (center.station[0]) {
    WindReport wr{};
    bool have = false;
    windSnapshot(&wr, &have);
    bool avail = have && wind_is_fresh(wr.obs_epoch, (int64_t)time(nullptr));
    char windText[16];
    format_wind(windText, sizeof windText, avail, wr.speed, wr.has_gust, wr.gust);
    canvas.setFont(nullptr);
    canvas.setTextSize(1);
    canvas.setTextWrap(false);
    canvas.setTextColor(COL_WIND);
    canvas.setCursor(189, 103);
    canvas.print(windText);
  }
  if (includeMarkers)
    for (int i = 0; i < g_displayMarkerCount; i++) {
      drawJetScaled(184 + g_displayMarkers[i].x, 4 + g_displayMarkers[i].y,
                    g_displayMarkers[i].heading, COL_BG, 0.25f);
      drawJetScaled(184 + g_displayMarkers[i].x, 4 + g_displayMarkers[i].y,
                    g_displayMarkers[i].heading,
                    g_displayMarkers[i].estimated ? COL_TURQ : COL_YELLOW, 0.20f);
    }
  if (includeMarkers && f_hasPos && mapXY(f_lat, f_lon, &mx, &my)) {
    drawJetScaled(184 + mx, 4 + my, f_heading, COL_BG, 0.49f);
    drawJetScaled(184 + mx, 4 + my, f_heading, COL_WHITE, 0.40f);
  }
}
static void drawRadar(int cx, int cy) {
  canvas.drawCircle(cx, cy, 44, COL_TURQ);
  canvas.drawCircle(cx, cy, 30, COL_ICE);
  canvas.drawCircle(cx, cy, 16, COL_DIM);
  int sweep = ((animPhase * 27) % 360);
  float rad = sweep * 3.14159265f / 180.0f;
  for (int k = 0; k < 4; k++) {
    float r = (k + 1) * 11.0f;
    int dx = cx + (int)lroundf(sin(rad) * r), dy = cy - (int)lroundf(cos(rad) * r);
    canvas.fillCircle(dx, dy, 2, COL_TURQ);
  }
  int dx = cx + (int)lroundf(sin(rad) * 44), dy = cy - (int)lroundf(cos(rad) * 44);
  canvas.drawLine(cx, cy, dx, dy, COL_TURQ);
  canvas.fillCircle(cx, cy, 2, COL_WHITE);
}
static void drawStrip(const char *v0, const char *v1, const char *v2, const char *v3,
                      bool v3IsDir) {
  canvas.fillRect(0, 120, LCD_W, LCD_H - 120, COL_STRIP);
  canvas.drawFastHLine(0, 119, LCD_W, COL_ICE);
  static const int centers[4] = {48, 132, 204, 281};
  static const int widths[4] = {90, 68, 66, 72};
  static const char *labels[3] = {"ALT FT", "SPEED KT", "DIST NM"};
  const char *vals[3] = {v0, v1, v2};
  char buf[48];
  for (int i = 0; i < 3; i++) {
    drawCentered(centers[i], 126, widths[i], nullptr, COL_ICE, labels[i], buf, sizeof buf);
    drawCentered(centers[i], 143, widths[i], &FreeSansBold12pt7b, COL_WHITE, vals[i], buf,
                 sizeof buf);
  }
  drawCentered(centers[3], 126, widths[3], nullptr, COL_ICE, v3IsDir ? "HDG" : "TRK", buf,
               sizeof buf);
  const GFXfont *vf = &FreeSansBold12pt7b;
  if (textWidth(vf, v3) > widths[3])
    vf = &FreeSansBold9pt7b;
  bool v3Numeric = strcmp(v3, "---") != 0;
  beginText(vf, COL_WHITE);
  int16_t bx, by;
  uint16_t bw, bh;
  canvas.getTextBounds(v3, 0, 0, &bx, &by, &bw, &bh);
  canvas.setCursor(centers[3] - (int)bw / 2 - bx - (v3Numeric ? 4 : 0), 143 - by);
  canvas.print(v3);
  if (v3Numeric) {
    int cx = centers[3] + (int)bw / 2 + 7 - 4;
    canvas.drawCircle(cx, 145, 2, COL_WHITE);
  }
}
static uint8_t g_ledReqR = 0, g_ledReqG = 0, g_ledReqB = 0;
static uint8_t g_ledLastR = 0xFF, g_ledLastG = 0xFF, g_ledLastB = 0xFF;
static unsigned long g_ledLastMs = 0;
static void updateLed(bool force) {
  unsigned long now = millis();
  if (!force && now - g_ledLastMs < 60UL)
    return;
  uint8_t r = 0, g = 0, b = 0;
  if (!strcmp(f_status, "WAITING")) {
    b = 8;
  } else if (!strcmp(f_status, "OFFLINE")) {
    r = LED_AMBER_R;
    g = LED_AMBER_G;
    b = LED_AMBER_B;
  } else if (!strcmp(f_status, "NOPLANES")) {
    r = 0;
    g = 0;
    b = 0;
  } else if (!strcmp(f_status, "FLIGHT")) {
    if (f_localDist <= 1.0f) {
      float phase = (float)(now % 2000UL) / 2000.0f;
      g = (uint8_t)(8 + 24.0f * (0.5f - 0.5f * cosf(2.0f * (float)M_PI * phase)));
    } else {
      float t = (6.0f - f_localDist) / 5.0f;
      if (t < 0.0f)
        t = 0.0f;
      if (t > 1.0f)
        t = 1.0f;
      uint8_t peak = (uint8_t)(4 + 28.0f * t);
      g = peak;
      b = peak;
    }
  }
  g_ledReqR = r;
  g_ledReqG = g;
  g_ledReqB = b;
  if (force || r != g_ledLastR || g != g_ledLastG || b != g_ledLastB) {
    rgbLedWrite(WS2812_GPIO, r, g, b);
    g_ledLastR = r;
    g_ledLastG = g;
    g_ledLastB = b;
  }
  g_ledLastMs = now;
}
static void render() {
  canvas.fillScreen(COL_BG);
  if (strcmp(f_status, "FLIGHT") != 0) {
    if (!strcmp(f_status, "WAITING")) {
      drawRadar(160, 51);
      char buf[48];
      const char *sub = g_wifiSetupNeeded ? "Wi-Fi setup via USB" : "Waiting for flight data";
      drawCentered(160, 105, 300, &FreeSansBold12pt7b, COL_WHITE,
                   g_wifiSetupNeeded ? "Set up tracker" : "Connecting", buf, sizeof buf);
      drawCentered(160, 139, 300, &FreeSans9pt7b, COL_ICE, sub, buf, sizeof buf);
      flushCanvas();
      return;
    }
    drawMap(false);
    char tmp[48];
    bool offline = !strcmp(f_status, "OFFLINE");
    drawFit(12, 28, 160, &FreeSansBold12pt7b, COL_WHITE,
            offline ? "Offline"
                    : (center.traffic == Traffic::Nearby ? "Clear skies" : "No matches"),
            tmp, sizeof tmp);
    drawFit(12, 62, 160, &FreeSans9pt7b, COL_ICE,
            g_wifiSetupNeeded
                ? "Wi-Fi setup"
                : (offline ? (WiFi.status() != WL_CONNECTED ? "Check Wi-Fi" : "Reconnecting...")
                           : (center.traffic == Traffic::Arrivals     ? "Arrivals"
                              : center.traffic == Traffic::Departures ? "Departures"
                              : center.traffic == Traffic::Both       ? "Airport traffic"
                                                                      : "Scanning...")),
            tmp, sizeof tmp);
    drawStrip("---", "---", "---", "---", false);
    flushCanvas();
    return;
  }
  char cs[16], al[32], ty[16];
  strncpy(cs, f_callsign, sizeof cs - 1);
  cs[sizeof cs - 1] = 0;
  strncpy(al, f_airline, sizeof al - 1);
  al[sizeof al - 1] = 0;
  strncpy(ty, f_type, sizeof ty - 1);
  ty[sizeof ty - 1] = 0;
  decodeUnderscores(cs);
  decodeUnderscores(al);
  decodeUnderscores(ty);
  const int textW = 166;
  canvas.fillCircle(18, 18, 4, COL_MINT);
  const char *mode = flightLabel(center, f_orig, f_dest, f_estimate);
  char tmp[48];
  drawFit(26, 10, 70, &FreeSansBold9pt7b, COL_MINT, mode, tmp, sizeof tmp);
  int modeW = textWidth(&FreeSansBold9pt7b, mode);
  drawFit(26 + modeW + 8, 10, (26 + textW) - 26 - modeW - 8, &FreeSans9pt7b, COL_ICE, ty, tmp,
          sizeof tmp);
  drawFit(12, 31, textW, &FreeSansBold18pt7b, COL_WHITE, cs[0] ? cs : "UNKNOWN", tmp, sizeof tmp);
  if (al[0] && strcmp(al, "?") != 0)
    drawFit(12, 64, textW, &FreeSans9pt7b, COL_ICE, al, tmp, sizeof tmp);
  else
    drawFit(12, 64, 181, &FreeSans9pt7b, COL_ICE, "Nearby aircraft", tmp, sizeof tmp);
  char route[24];
  if (f_estimate != Estimate::None)
    snprintf(route, sizeof route, "Est. %s", estimateName(f_estimate));
  else
    snprintf(route, sizeof route, "%s > %s", f_orig[0] && f_orig[0] != '?' ? f_orig : "---",
             f_dest[0] && f_dest[0] != '?' ? f_dest : "---");
  drawFit(12, 89, textW,
          textWidth(&FreeSansBold12pt7b, route) > textW ? &FreeSansBold9pt7b : &FreeSansBold12pt7b,
          f_estimate == Estimate::None ? COL_MINT : COL_TURQ, route, tmp, sizeof tmp);
  drawMap();
  // Bottom strip
  char a[24], s[24], r[24], h[8];
  fmtComma(a, sizeof a, (long)lroundf(f_alt));
  snprintf(s, sizeof s, "%.0f", f_speed);
  snprintf(r, sizeof r, "%.1f", f_dist);
  if (f_dirValid)
    snprintf(h, sizeof h, "%03d", ((f_dirDeg % 360) + 360) % 360);
  else
    strcpy(h, "---");
  drawStrip(a, s, r, h, f_dirValid && f_dirIsHeading);
  flushCanvas();
}
static void adsbStart();
static void adsbDrain();
static void adsbSerialLine(char *line);
static void runSelfTest();
void setup() {
  Serial.begin(115200);
  Serial.setTimeout(0);
  initDisplay();
  adsbStart();
  updateLed(true);
  render();
}
void loop() {
  static bool overflow = false;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n') {
      lineBuf[lineLen] = 0;
      if (overflow)
        Serial.println("SET ERR");
      else if (lineLen)
        adsbSerialLine(lineBuf);
      memset(lineBuf, 0, sizeof lineBuf);
      lineLen = 0;
      overflow = false;
    } else if (c != '\r') {
      if (!c || lineLen >= sizeof lineBuf - 1)
        overflow = true;
      else
        lineBuf[lineLen++] = c;
    }
  }
  adsbDrain();
  if (!haveFrame && !g_wifiSetupNeeded && millis() > 20000 && WiFi.status() != WL_CONNECTED) {
    strcpy(f_status, "OFFLINE");
    haveFrame = true;
    dirty = true;
  }
  updateLed(false);
  unsigned long now = millis();
  if (haveFrame && strcmp(f_status, "OFFLINE") != 0 && now - lastValidMs > OFFLINE_AFTER_MS) {
    strncpy(f_status, "OFFLINE", sizeof f_status - 1);
    dirty = true;
  }
  if (now - lastAnimMs >= 400) {
    lastAnimMs = now;
    animPhase++;
    if (haveFrame)
      dirty = true;
  }
  if (dirty) {
    dirty = false;
    render();
  }
  delay(1);
}

// ---- Standalone ADS-B worker (one request at a time, main loop stays responsive) ----
struct AdsbResult {
  uint32_t key;
  Estimate estimate;
  char status[12];
  char callsign[16];
  char airline[32];
  char type[16];
  char orig[8];
  char dest[8];
  float alt;
  float speed;
  float localDist;
  double lat;
  double lon;
  int heading;
  int age;
  int trueHeading;
  bool hasTrueHeading;
  int magHeading;
  bool hasMagHeading;
  int track;
  bool hasTrack;
};
struct Frame {
  AdsbResult plane;
  Marker markers[128];
  int count;
};
struct Candidate {
  AdsbResult result;
  float seen;
};
static Candidate g_candidates[128];
static int g_candidateCount = 0;
static QueueHandle_t g_resultQ = nullptr;
static int tlsCode = 0, tlsFlags = 0, tlsRet = 0;
static volatile int g_lastHttpStatus = 0;
static volatile int g_lastHttpErr = 0;
static volatile unsigned long g_feedSuccessCount = 0;
static volatile unsigned long g_lastResultMs = 0;
static volatile double g_lastLat = 0, g_lastLon = 0;
static esp_http_client_handle_t g_feedClient = nullptr;
static char g_lastSelected[16] = "";
static volatile float g_lastDistance = -1;
static unsigned long g_lastFeedOkMs = 0;
static bool g_haveFeedOk = false;
static bool g_haveCreds = false;
static void wifiStart() {
  if (!g_haveCreds)
    return;
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  esp_wifi_set_protocol(WIFI_IF_STA, WIFI_PROTOCOL_11B | WIFI_PROTOCOL_11G | WIFI_PROTOCOL_11N);
  esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW_HT20);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(center.ssid, center.pass[0] ? center.pass : nullptr);
}
static void wifiReset() {
  if (!g_haveCreds)
    return;
  WiFi.disconnect(true, false);
  delay(300);
  wifiStart();
}
static void adsbSerialLine(char *line) {
  if (!strcmp(line, "ROUTE")) {
    if (strcmp(f_status, "FLIGHT") != 0) {
      Serial.println("ROUTE callsign=--- orig=--- dest=--- estimate=none label=---");
      return;
    }
    char degStr[8];
    if (f_dirValid)
      snprintf(degStr, sizeof degStr, "%03d", ((f_dirDeg % 360) + 360) % 360);
    else
      strcpy(degStr, "---");
    Serial.printf("ROUTE callsign=%s orig=%s dest=%s type=%s degrees=%s estimate=%s label=%s "
                  "hex=%06lx distance_nm=%.3f alt=%.0f\n",
                  f_callsign[0] ? f_callsign : "---",
                  f_orig[0] && f_orig[0] != '?' ? f_orig : "---",
                  f_dest[0] && f_dest[0] != '?' ? f_dest : "---",
                  f_dirValid ? (f_dirIsHeading ? "HDG" : "TRK") : "---", degStr,
                  estimateName(f_estimate), flightLabel(center, f_orig, f_dest, f_estimate),
                  (unsigned long)f_aircraftKey, (double)f_dist, (double)f_alt);
    return;
  }
  if (!strcmp(line, "LED")) {
    Serial.printf("LED status=%s r=%d g=%d b=%d local_nm=%.1f\n", f_status, (int)g_ledReqR,
                  (int)g_ledReqG, (int)g_ledReqB, (double)f_localDist);
    return;
  }
  if (!strcmp(line, "WIND")) {
    WindReport wr{};
    bool have = false;
    windSnapshot(&wr, &have);
    bool avail = have && wind_is_fresh(wr.obs_epoch, (int64_t)time(nullptr));
    char windText[16];
    format_wind(windText, sizeof windText, avail, wr.speed, wr.has_gust, wr.gust);
    Serial.printf("WIND %s http_status=%d http_err=%d obs_time=%lld\n", windText, g_windHttpStatus,
                  g_windHttpErr, have ? wr.obs_epoch : 0LL);
    return;
  }
  if (!strcmp(line, "SELFTEST")) {
    if (g_haveCreds) {
      Serial.println("SELFTEST ERR creds");
      return;
    }
    runSelfTest();
    return;
  }
  if (!strcmp(line, "HELLO")) {
    Serial.println(g_haveCreds ? "SKY2 READY" : "SKY2 NEW");
    return;
  }
  if (!strncmp(line, "SET ", 4) || !strcmp(line, "RESET SETTINGS")) {
    bool reset = !strcmp(line, "RESET SETTINGS");
    Settings next = center;
    if (!reset && !parseSettings(line + 4, next)) {
      Serial.println("SET ERR");
      return;
    }
    Preferences prefs;
    if (!prefs.begin("sky", false)) {
      Serial.println("SET ERR");
      return;
    }
    bool saved =
        reset ? prefs.clear() : prefs.putBytes("config2", &next, sizeof next) == sizeof next;
    if (saved && !reset && prefs.isKey("config1"))
      prefs.remove("config1");
    prefs.end();
    if (!saved) {
      Serial.println("SET ERR");
      return;
    }
    Serial.println("SET OK");
    Serial.flush();
    delay(500);
    ESP.restart();
    return;
  }
  if (!strncmp(line, "STATUS", 6)) {
    const char *tlsErr = esp_err_to_name(g_lastHttpErr);
    Serial.printf(
        "STATUS mode=%s version=trend2 wifi=%d ip=%s rssi=%d heap_free=%u heap_min=%u "
        "heap_largest=%u "
        "http_status=%d "
        "http_err=%d feed_ok=%lu last_result_age_ms=%lu lat=%.4f lon=%.4f tls=%s tls_code=%d "
        "tls_flags=%d tls_ret=%d epoch=%lld selected=%s distance_nm=%.1f creds=%d displayed=%d\n",
        modeName(center.traffic), (int)WiFi.status(),
        WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString().c_str() : "-", WiFi.RSSI(),
        (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
        (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT), g_lastHttpStatus,
        g_lastHttpErr, g_feedSuccessCount, g_lastResultMs ? millis() - g_lastResultMs : 0UL,
        g_lastLat, g_lastLon, tlsErr, tlsCode, tlsFlags, tlsRet, (long long)time(nullptr),
        g_lastSelected, (double)g_lastDistance, g_haveCreds ? 1 : 0, g_displayedCount);
  }
}
// Streaming parser state
struct FeedState {
  char obj[4096];
  size_t len;
  int depth;
  int bracketDepth;
  bool inStr, esc, inAc, seenAcBracket, acDone;
  bool inNow;
  int64_t nowMs;
  int objCount;
  char trailer[512];
  size_t trailerLen;
};
static FeedState g_feed;
static void feedFinishObject() {
  if (g_feed.len >= sizeof(g_feed.obj))
    return;
  g_feed.obj[g_feed.len] = 0;
  cJSON *root = cJSON_Parse(g_feed.obj);
  if (!root) {
    return;
  }
  cJSON *alt = cJSON_GetObjectItemCaseSensitive(root, "alt_baro"),
        *seen = cJSON_GetObjectItemCaseSensitive(root, "seen_pos"),
        *seen2 = cJSON_GetObjectItemCaseSensitive(root, "seen");
  if (!cJSON_IsNumber(alt)) {
    cJSON_Delete(root);
    return;
  }
  double altv = cJSON_GetNumberValue(alt);
  double seenV = cJSON_IsNumber(seen) ? cJSON_GetNumberValue(seen)
                                      : (cJSON_IsNumber(seen2) ? cJSON_GetNumberValue(seen2) : 999);
  double lat = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(root, "lat"));
  double lon = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(root, "lon"));
  if (!cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(root, "lat")) ||
      !cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(root, "lon"))) {
    cJSON_Delete(root);
    return;
  }
  double local = haversine_nm(center.lat, center.lon, lat, lon);
  if (altv <= 0 || local > LOCAL_RADIUS_NM) {
    cJSON_Delete(root);
    return;
  }
  if (seenV > 10.0) {
    cJSON_Delete(root);
    return;
  }

  AdsbResult r{};
  r.alt = (float)altv;
  cJSON *gsItem = cJSON_GetObjectItemCaseSensitive(root, "gs");
  double gsv = cJSON_IsNumber(gsItem) ? cJSON_GetNumberValue(gsItem) : 0.0;
  if (!isfinite(gsv))
    gsv = 0.0;
  r.speed = (float)gsv;
  cJSON *trItem = cJSON_GetObjectItemCaseSensitive(root, "track");
  cJSON *hdItem = cJSON_GetObjectItemCaseSensitive(root, "true_heading");
  cJSON *mgItem = cJSON_GetObjectItemCaseSensitive(root, "mag_heading");
  r.hasTrack = cJSON_IsNumber(trItem);
  r.track = r.hasTrack ? (int)lround(cJSON_GetNumberValue(trItem)) : 0;
  r.hasTrueHeading = cJSON_IsNumber(hdItem);
  r.trueHeading = r.hasTrueHeading ? (int)lround(cJSON_GetNumberValue(hdItem)) : 0;
  r.hasMagHeading = cJSON_IsNumber(mgItem);
  r.magHeading = r.hasMagHeading ? (int)lround(cJSON_GetNumberValue(mgItem)) : 0;
  r.heading = r.hasTrack
                  ? r.track
                  : (r.hasTrueHeading ? r.trueHeading : (r.hasMagHeading ? r.magHeading : 0));
  r.age = (int)seenV;
  r.localDist = (float)local;
  r.lat = lat;
  r.lon = lon;
  const char *fl = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "flight"));
  const char *hx = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "hex"));
  snprintf(r.callsign, sizeof r.callsign, "%s", fl && *fl ? fl : (hx ? hx : ""));
  sanitize_callsign_net(r.callsign);
  if (!r.callsign[0] && hx) {
    snprintf(r.callsign, sizeof r.callsign, "%s", hx);
    sanitize_callsign_net(r.callsign);
  }
  snprintf(r.type, sizeof r.type, "%s",
           cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "t"))
               ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(root, "t"))
               : "?");
  snprintf(r.airline, sizeof r.airline, "%s", airline_from_callsign_net(r.callsign));
  r.key = aircraftKey(hx);
  if (g_candidateCount < 128)
    g_candidates[g_candidateCount++] = {r, (float)seenV};
  cJSON_Delete(root);
}
static esp_err_t feedEvent(esp_http_client_event_t *e) {
  switch (e->event_id) {
  case HTTP_EVENT_ON_HEADER:
    break;
  case HTTP_EVENT_ON_DATA: {
    if (e->data_len <= 0)
      break;
    if (g_feed.acDone) {
      for (int i = 0; i < e->data_len && g_feed.trailerLen < sizeof(g_feed.trailer) - 1; i++) {
        g_feed.trailer[g_feed.trailerLen++] = static_cast<const char *>(e->data)[i];
      }
      g_feed.trailer[g_feed.trailerLen] = 0;
      break;
    }
    int startIdx = 0;
    if (!g_feed.seenAcBracket) {
      for (int i = 0; i < e->data_len; i++) {
        if (static_cast<const char *>(e->data)[i] == '[') {
          g_feed.seenAcBracket = true;
          g_feed.inAc = true;
          g_feed.bracketDepth = 1;
          startIdx = i + 1;
          break;
        }
      }
      if (!g_feed.seenAcBracket)
        break;
    }
    for (int i = startIdx; i < e->data_len; i++) {
      unsigned char uc = static_cast<const char *>(e->data)[i];
      char c = (char)uc;
      if (g_feed.acDone) {
        if (g_feed.trailerLen < sizeof(g_feed.trailer) - 1)
          g_feed.trailer[g_feed.trailerLen++] = c;
        continue;
      }
      if (g_feed.inStr) {
        if (g_feed.depth > 0 && g_feed.len < sizeof(g_feed.obj) - 1)
          g_feed.obj[g_feed.len++] = c;
        if (g_feed.esc)
          g_feed.esc = false;
        else if (c == '\\')
          g_feed.esc = true;
        else if (c == '"')
          g_feed.inStr = false;
        continue;
      }
      if (c == '"') {
        g_feed.inStr = true;
        if (g_feed.depth > 0 && g_feed.len < sizeof(g_feed.obj) - 1)
          g_feed.obj[g_feed.len++] = c;
        continue;
      }
      if (c == '[' && g_feed.depth == 0) {
        g_feed.bracketDepth++;
        continue;
      }
      if (c == ']' && g_feed.depth == 0) {
        g_feed.bracketDepth--;
        if (g_feed.bracketDepth <= 0) {
          g_feed.acDone = true;
          g_feed.inAc = false;
        }
        continue;
      }
      if (c == '{') {
        g_feed.depth++;
        if (g_feed.len < sizeof(g_feed.obj) - 1)
          g_feed.obj[g_feed.len++] = c;
        continue;
      }
      if (c == '}') {
        if (g_feed.depth > 0) {
          g_feed.depth--;
          if (g_feed.len < sizeof(g_feed.obj) - 1)
            g_feed.obj[g_feed.len++] = c;
          if (g_feed.depth == 0) {
            feedFinishObject();
            g_feed.len = 0;
          }
        }
        continue;
      }
      if (g_feed.depth > 0 && g_feed.len < sizeof(g_feed.obj) - 1)
        g_feed.obj[g_feed.len++] = c;
    }
    break;
  }
  case HTTP_EVENT_DISCONNECTED: {
    if (e->data)
      tlsRet =
          esp_tls_get_and_clear_last_error((esp_tls_error_handle_t)e->data, &tlsCode, &tlsFlags);
    break;
  }
  case HTTP_EVENT_ON_FINISH: {
    g_feed.trailer[g_feed.trailerLen] = 0;
    const char *p = strstr(g_feed.trailer, "\"now\"");
    if (p) {
      const char *q = strchr(p + 5, ':');
      if (q) {
        char *endp = nullptr;
        long long v = strtoll(q + 1, &endp, 10);
        if (endp != q + 1 && v > 0)
          g_feed.nowMs = (int64_t)v;
      }
    }
    break;
  }
  default:
    break;
  }
  return ESP_OK;
}
static char g_routeBuf[4096];
static size_t g_routeBufLen = 0;
static esp_err_t routeDataEvent(esp_http_client_event_t *e) {
  if (e->event_id == HTTP_EVENT_ON_HEADER) {
    g_routeBufLen = 0;
  }
  if (e->event_id == HTTP_EVENT_ON_DATA && e->data_len > 0) {
    if (g_routeBufLen + (size_t)e->data_len < sizeof(g_routeBuf)) {
      memcpy(g_routeBuf + g_routeBufLen, e->data, e->data_len);
      g_routeBufLen += e->data_len;
      g_routeBuf[g_routeBufLen] = 0;
    }
  }
  return ESP_OK;
}
static const char *jsonStr(cJSON *item, const char *key) {
  cJSON *v = item ? cJSON_GetObjectItemCaseSensitive(item, key) : nullptr;
  const char *r = cJSON_IsString(v) ? cJSON_GetStringValue(v) : nullptr;
  return r ? r : "";
}
struct RouteCacheEntry {
  char cs[16];
  char o[8];
  char d[8];
  bool hit;
  bool pending;
  uint32_t ms;
};
static RouteCacheEntry g_routeCache[128];
static int g_routeCacheNext = 0;
static RouteCacheEntry *routeCacheFind(const char *cs) {
  for (auto &e : g_routeCache)
    if (e.cs[0] && !strcmp(e.cs, cs))
      return &e;
  return nullptr;
}
static void routeCacheStore(const char *cs, const char *o, const char *d, bool hit) {
  RouteCacheEntry *e = routeCacheFind(cs);
  if (!e) {
    e = &g_routeCache[g_routeCacheNext];
    g_routeCacheNext = (g_routeCacheNext + 1) % 128;
  }
  snprintf(e->cs, sizeof e->cs, "%s", cs);
  snprintf(e->o, sizeof e->o, "%s", o);
  snprintf(e->d, sizeof e->d, "%s", d);
  e->hit = hit;
  e->pending = false;
  e->ms = millis();
}
// Returns true only on fresh hit; false if miss/expired (caller may fetch).
static bool routeCacheLookup(const char *cs, char *o, char *d) {
  o[0] = 0;
  d[0] = 0;
  RouteCacheEntry *e = routeCacheFind(cs);
  if (!e)
    return false;
  if (millis() - e->ms < (e->hit ? 86400000UL : 300000UL)) {
    if (e->hit && e->o[0] && e->d[0]) {
      strcpy(o, e->o);
      strcpy(d, e->d);
      return true;
    }
  }
  return false;
}
static bool routeCacheFreshNegative(const char *cs) {
  RouteCacheEntry *e = routeCacheFind(cs);
  return e && !e->hit && millis() - e->ms < 300000UL;
}
static bool routeCachePending(const char *cs) {
  RouteCacheEntry *e = routeCacheFind(cs);
  return e && e->pending;
}
static void routeCacheMarkPending(const char *cs) {
  RouteCacheEntry *e = routeCacheFind(cs);
  if (e)
    e->pending = true;
}
static bool validCode(const char *c) {
  size_t n = strlen(c);
  if (n != 3 && n != 4)
    return false;
  for (size_t i = 0; i < n; i++)
    if (!((c[i] >= 'A' && c[i] <= 'Z') || (c[i] >= '0' && c[i] <= '9')))
      return false;
  return true;
}
static void extractCode(cJSON *node, char *out) {
  out[0] = 0;
  if (!node)
    return;
  // Legacy selections may have only the ICAO identifier. Match either alias
  // before preferring the shorter IATA code for the display.
  for (const char *key : {"iata", "iata_code", "icao", "icao_code"}) {
    if (matchesAirport(center, jsonStr(node, key))) {
      snprintf(out, 8, "%s", center.label);
      return;
    }
  }
  const char *v = "";
  for (const char *k : {"iata", "iata_code", "icao", "icao_code"}) {
    v = jsonStr(node, k);
    if (validCode(v))
      break;
    v = "";
  }
  if (v[0])
    snprintf(out, 8, "%s", v);
}
static bool routePairValid(const char *o, const char *d) { return validCode(o) && validCode(d); }
static bool httpGetJson(const char *url) {
  g_routeBufLen = 0;
  g_routeBuf[0] = 0;
  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.method = HTTP_METHOD_GET;
  cfg.crt_bundle_attach = esp_crt_bundle_attach;
  cfg.timeout_ms = 3500;
  cfg.keep_alive_enable = true;
  cfg.keep_alive_idle = 30;
  cfg.keep_alive_interval = 15;
  cfg.buffer_size = 4096;
  cfg.event_handler = routeDataEvent;
  esp_http_client_handle_t cl = esp_http_client_init(&cfg);
  if (!cl)
    return false;
  esp_err_t err = esp_http_client_perform(cl);
  int code = esp_http_client_get_status_code(cl);
  esp_http_client_cleanup(cl);
  return err == ESP_OK && code == 200 && g_routeBufLen > 0;
}
static bool fetchRoutePrimary(const char *cs, char *o, char *d) {
  o[0] = 0;
  d[0] = 0;
  if (!cs[0])
    return false;
  char url[256];
  snprintf(url, sizeof url, "%s%s", ROUTE_API_BASE, cs);
  if (!httpGetJson(url)) {
    routeCacheStore(cs, "", "", false);
    routeCacheMarkPending(cs);
    return false;
  }
  cJSON *r = cJSON_Parse(g_routeBuf);
  if (!r) {
    routeCacheStore(cs, "", "", false);
    routeCacheMarkPending(cs);
    return false;
  }
  cJSON *fr = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(r, "response"),
                                               "flightroute");
  extractCode(fr ? cJSON_GetObjectItemCaseSensitive(fr, "origin") : nullptr, o);
  extractCode(fr ? cJSON_GetObjectItemCaseSensitive(fr, "destination") : nullptr, d);
  bool ok = routePairValid(o, d);
  if (!ok) {
    o[0] = 0;
    d[0] = 0;
  }
  routeCacheStore(cs, ok ? o : "", ok ? d : "", ok);
  if (!ok)
    routeCacheMarkPending(cs);
  cJSON_Delete(r);
  return ok;
}
static bool fetchRouteHexdb(const char *cs, char *o, char *d) {
  o[0] = 0;
  d[0] = 0;
  if (!cs[0])
    return false;
  char url[256];
  snprintf(url, sizeof url, "https://hexdb.io/api/v2/routes/%s", cs);
  if (!httpGetJson(url)) {
    routeCacheStore(cs, "", "", false);
    return false;
  }
  cJSON *r = cJSON_Parse(g_routeBuf);
  if (!r) {
    routeCacheStore(cs, "", "", false);
    return false;
  }
  extractCode(cJSON_GetObjectItemCaseSensitive(r, "origin"), o);
  extractCode(cJSON_GetObjectItemCaseSensitive(r, "destination"), d);
  bool ok = routePairValid(o, d);
  if (!ok) {
    o[0] = 0;
    d[0] = 0;
  }
  routeCacheStore(cs, ok ? o : "", ok ? d : "", ok);
  cJSON_Delete(r);
  return ok;
}
static bool fetchWind() {
  g_windLastAttemptMs = millis();
  g_routeBufLen = 0;
  g_routeBuf[0] = 0;
  char url[128];
  snprintf(url, sizeof url, "https://aviationweather.gov/api/data/metar?ids=%s&format=json",
           center.station);
  esp_http_client_config_t cfg = {};
  cfg.url = url;
  cfg.method = HTTP_METHOD_GET;
  cfg.crt_bundle_attach = esp_crt_bundle_attach;
  cfg.timeout_ms = 4000;
  cfg.user_agent = "SkyRadar/1.0";
  cfg.buffer_size = 4096;
  cfg.event_handler = routeDataEvent;
  esp_http_client_handle_t cl = esp_http_client_init(&cfg);
  if (!cl) {
    g_windHttpStatus = 0;
    g_windHttpErr = (int)ESP_FAIL;
    g_windLastOk = false;
    return false;
  }
  esp_err_t err = esp_http_client_perform(cl);
  int code = esp_http_client_get_status_code(cl);
  esp_http_client_cleanup(cl);
  g_windHttpStatus = code;
  g_windHttpErr = (int)err;
  g_windLastOk = false;
  if (err != ESP_OK || code != 200 || !g_routeBufLen)
    return false;
  cJSON *arr = cJSON_Parse(g_routeBuf);
  if (!cJSON_IsArray(arr) || cJSON_GetArraySize(arr) < 1) {
    if (arr)
      cJSON_Delete(arr);
    return false;
  }
  cJSON *first = cJSON_GetArrayItem(arr, 0);
  const char *id = cJSON_IsString(cJSON_GetObjectItemCaseSensitive(first, "icaoId"))
                       ? cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(first, "icaoId"))
                       : nullptr;
  cJSON *obs = cJSON_GetObjectItemCaseSensitive(first, "obsTime");
  cJSON *wspd = cJSON_GetObjectItemCaseSensitive(first, "wspd");
  cJSON *wgst = cJSON_GetObjectItemCaseSensitive(first, "wgst");
  bool ok = id && !strcmp(id, center.station) && cJSON_IsNumber(obs) && cJSON_IsNumber(wspd);
  WindReport wr{};
  wr.has_gust = false;
  wr.gust = 0;
  if (ok) {
    wr.obs_epoch = (int64_t)lround(cJSON_GetNumberValue(obs));
    double spd = cJSON_GetNumberValue(wspd);
    if (!isfinite(spd) || spd < 0)
      ok = false;
    else {
      wr.speed = (int)lround(spd);
      if (cJSON_IsNumber(wgst)) {
        double g = cJSON_GetNumberValue(wgst);
        if (isfinite(g) && g >= 0) {
          wr.has_gust = true;
          wr.gust = (int)lround(g);
        }
      }
    }
    if (ok && !wind_is_fresh(wr.obs_epoch, (int64_t)time(nullptr)))
      ok = false;
  }
  cJSON_Delete(arr);
  if (!ok)
    return false;
  windStore(wr);
  g_windLastOk = true;
  return true;
}
static void adsbWorker(void *) {
  bool clockStarted = false;
  unsigned failures = 0;
  uint32_t backoffMs = 2000;
  unsigned long disconnectedSince = 0;
  bool windPrimed = false;
  for (;;) {

    if (WiFi.status() != WL_CONNECTED) {
      if (!disconnectedSince)
        disconnectedSince = millis();
      if (millis() - disconnectedSince >= 20000UL) {
        if (g_feedClient) {
          esp_http_client_cleanup(g_feedClient);
          g_feedClient = nullptr;
        }
        failures = 0;
        backoffMs = 2000;
        disconnectedSince = millis();
        wifiReset();
        vTaskDelay(pdMS_TO_TICKS(1000));
        continue;
      }
      vTaskDelay(pdMS_TO_TICKS(1000));
      continue;
    }
    disconnectedSince = 0;
    if (!clockStarted) {
      configTime(0, 0, "pool.ntp.org", "time.nist.gov");
      clockStarted = true;
      uint32_t t0 = millis();
      while (time(nullptr) < 1700000000L && millis() - t0 < 10000)
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    unsigned long start = millis();
    memset(&g_feed, 0, sizeof g_feed);
    g_candidateCount = 0;
    if (!g_feedClient) {
      esp_http_client_config_t cfg = {};
      cfg.url = feedUrl;
      cfg.method = HTTP_METHOD_GET;
      cfg.crt_bundle_attach = esp_crt_bundle_attach;
      cfg.timeout_ms = HTTP_TIMEOUT_MS;
      cfg.keep_alive_enable = true;
      cfg.keep_alive_idle = 30;
      cfg.keep_alive_interval = 15;
      cfg.buffer_size = 4096;
      cfg.event_handler = feedEvent;
      g_feedClient = esp_http_client_init(&cfg);
    }
    esp_http_client_handle_t cl = g_feedClient;
    esp_err_t err = cl ? esp_http_client_perform(cl) : ESP_FAIL;
    int code = cl ? esp_http_client_get_status_code(cl) : 0;
    if (err != ESP_OK || code != 200) {
      if (cl) {
        esp_http_client_cleanup(cl);
        g_feedClient = nullptr;
      }
    } else {
      g_feedSuccessCount++;
      g_lastResultMs = millis();
      g_lastFeedOkMs = millis();
      g_haveFeedOk = true;
    }
    g_lastHttpErr = (int)err;
    g_lastHttpStatus = code;
    bool justReset = false;
    if (err == ESP_OK) {
      failures = 0;
    } else if (++failures >= 2) {
      failures = 0;
      backoffMs = 2000;
      justReset = true;
      wifiReset();
    }
    Frame frame{};
    strcpy(frame.plane.status, "WAITING");
    if (err == ESP_OK && code == 200) {
      const char *lookupCallsign = nullptr;
      int64_t snapMs = (int64_t)time(nullptr) * 1000LL;
      double snapAge = (g_feed.nowMs > 0) ? (double)(snapMs - g_feed.nowMs) / 1000.0 : 1e9;
      if (g_feed.nowMs <= 0 || g_feed.nowMs < 1700000000000LL || snapAge > 10.0) {
        strcpy(frame.plane.status, "OFFLINE");
      } else {
        // Keep resolving routes even when a provisional direction is available.
        int bestIdx = -1, lookup = -1;
        bool visible[128] = {};
        for (int i = 0; i < g_candidateCount; i++) {
          auto &candidate = g_candidates[i];
          auto &plane = candidate.result;
          if (candidate.seen + snapAge > 10.0)
            continue;
          const bool known = routeCacheLookup(plane.callsign, plane.orig, plane.dest);
          if (!known && plane.callsign[0] &&
              (routeCachePending(plane.callsign) || !routeCacheFreshNegative(plane.callsign)) &&
              (lookup < 0 || plane.localDist < g_candidates[lookup].result.localDist))
            lookup = i;
          Estimate trend = Estimate::None;
          if (center.traffic != Traffic::Nearby) {
            int64_t positionMs = g_feed.nowMs - (int64_t)lroundf(candidate.seen * 1000.f);
            bool strong = false;
            trend = history.observe(plane.key, positionMs, plane.localDist, plane.alt, &strong);
            if (routeConflict(center, plane.orig, plane.dest, trend, strong)) {
              plane.orig[0] = plane.dest[0] = 0;
            }
          }
          if (!selectTraffic(center, plane.orig, plane.dest, trend, plane.estimate))
            continue;
          visible[i] = true;
          if (bestIdx < 0 || plane.localDist < g_candidates[bestIdx].result.localDist)
            bestIdx = i;
        }
        if (bestIdx < 0) {
          strcpy(frame.plane.status, "NOPLANES");
          g_lastSelected[0] = 0;
          g_lastDistance = -1;
        } else {
          auto &out = frame.plane;
          out = g_candidates[bestIdx].result;
          out.age = (int)lroundf(g_candidates[bestIdx].seen + (float)snapAge);
          strcpy(out.status, "FLIGHT");
          strcpy(g_lastSelected, out.callsign);
          g_lastDistance = out.localDist;
          g_lastLat = out.lat;
          g_lastLon = out.lon;
          for (int i = 0; i < g_candidateCount && frame.count < 128; i++) {
            if (!visible[i] || i == bestIdx)
              continue;
            auto &plane = g_candidates[i].result;
            int mx, my;
            if (mapXY(plane.lat, plane.lon, &mx, &my))
              frame.markers[frame.count++] = {(uint8_t)mx, (uint8_t)my, (int16_t)plane.heading,
                                              plane.estimate != Estimate::None};
          }
        }
        if (center.traffic == Traffic::Nearby && lookup != bestIdx)
          lookup = -1;
        if (lookup >= 0)
          lookupCallsign = g_candidates[lookup].result.callsign;
      }
      if (g_resultQ)
        xQueueSend(g_resultQ, &frame, 0);
      if (lookupCallsign) {
        char o[8], d[8];
        if (routeCachePending(lookupCallsign))
          fetchRouteHexdb(lookupCallsign, o, d);
        else
          fetchRoutePrimary(lookupCallsign, o, d);
      }
      windPrimed = true;
      backoffMs = 2000;
    } else if (!g_haveFeedOk || millis() - g_lastFeedOkMs > 8000UL) {
      strcpy(frame.plane.status, "OFFLINE");
      if (g_resultQ)
        xQueueSend(g_resultQ, &frame, 0);
    } else {
    }
    if (windPrimed && center.station[0]) {
      unsigned long interval = !g_windLastAttemptMs ? 0UL : (g_windLastOk ? 300000UL : 90000UL);
      if (!g_windLastAttemptMs || millis() - g_windLastAttemptMs >= interval)
        fetchWind();
    }
    unsigned long elapsed = millis() - start;
    unsigned long wait;
    if (err == ESP_OK && code == 200) {
      unsigned long target = POLL_INTERVAL_MS > elapsed ? POLL_INTERVAL_MS - elapsed : 0;
      wait = target > 1250UL ? target : 1250UL;
      backoffMs = 2000;
    } else {
      backoffMs = min<uint32_t>(30000, backoffMs * 2);
      wait = backoffMs;
    }
    if (justReset && wait > 2000UL)
      wait = 2000UL;
    vTaskDelay(pdMS_TO_TICKS(wait));
  }
}
static void adsbStart() {
  Preferences prefs;
  Settings saved;
  if (prefs.begin("sky", true)) {
    if (prefs.getBytesLength("config2") == sizeof saved &&
        prefs.getBytes("config2", &saved, sizeof saved) == sizeof saved && validSettings(saved)) {
      center = saved;
      g_haveCreds = true;
    } else {
      LegacySettings previous;
      if (prefs.getBytesLength("config1") == sizeof previous &&
          prefs.getBytes("config1", &previous, sizeof previous) == sizeof previous) {
        upgrade(saved, previous);
        if (validSettings(saved)) {
          center = saved;
          g_haveCreds = true;
        }
      }
    }
    prefs.end();
  }
  if (!g_haveCreds) {
    g_wifiSetupNeeded = true;
    return;
  }
  snprintf(feedUrl, sizeof feedUrl, "https://opendata.adsb.fi/api/v3/lat/%.6f/lon/%.6f/dist/6",
           center.lat, center.lon);
  wifiStart();
  g_resultQ = xQueueCreate(2, sizeof(Frame));
  if (!g_resultQ) {
    Serial.println("ADSB QUEUE ERR");
    return;
  }
  if (ESP.getFreeHeap() < 32768) {
    Serial.printf("ADSB HEAP LOW free=%u\n", (unsigned)ESP.getFreeHeap());
    return;
  }
  xTaskCreate(adsbWorker, "adsb", 32768, nullptr, 1, nullptr);
}
// Drain worker results in loop (called via dirty flag integration: poll queue here)
static void adsbDrain() {
  Frame fr;
  while (g_resultQ && xQueueReceive(g_resultQ, &fr, 0) == pdTRUE) {
    AdsbResult r = fr.plane;
    f_estimate = r.estimate;
    strncpy(f_status, r.status, sizeof f_status - 1);
    if (!strcmp(r.status, "FLIGHT")) {
      strncpy(f_callsign, r.callsign, sizeof f_callsign - 1);
      strncpy(f_airline, r.airline, sizeof f_airline - 1);
      strncpy(f_type, r.type, sizeof f_type - 1);
      strncpy(f_orig, r.orig, sizeof f_orig - 1);
      strncpy(f_dest, r.dest, sizeof f_dest - 1);
      f_aircraftKey = r.key;
      f_alt = r.alt;
      f_speed = r.speed;
      f_dist = r.localDist;
      f_localDist = r.localDist;
      f_heading = r.heading;
      f_age = r.age;
      if (r.hasTrueHeading) {
        f_dirDeg = r.trueHeading;
        f_dirValid = true;
        f_dirIsHeading = true;
      } else if (r.hasMagHeading) {
        f_dirDeg = r.magHeading;
        f_dirValid = true;
        f_dirIsHeading = true;
      } else if (r.hasTrack) {
        f_dirDeg = r.track;
        f_dirValid = true;
        f_dirIsHeading = false;
      } else {
        f_dirValid = false;
        f_dirIsHeading = false;
      }
      f_lat = r.lat;
      f_lon = r.lon;
      f_hasPos = true;
      memcpy(g_displayMarkers, fr.markers, sizeof fr.markers);
      g_displayMarkerCount = fr.count;
      g_displayedCount = fr.count;
    } else {
      f_hasPos = false;
      g_displayMarkerCount = 0;
      g_displayedCount = 0;
    }
    haveFrame = true;
    dirty = true;
    lastValidMs = millis();
  }
}

static void runSelfTest() {
  if (g_haveCreds)
    return;
  memset(&g_feed, 0, sizeof g_feed);
  g_candidateCount = 0;
  int64_t nowMs = (time(nullptr) > 1700000000L) ? (int64_t)time(nullptr) * 1000LL : 1760000000000LL;
  char json[1024];
  snprintf(json, sizeof json,
           "{\"ac\":["
           "{\"flight\":\"UAL123\",\"hex\":\"abc123\",\"alt_baro\":10000,\"seen_pos\":1,\"lat\":37."
           "63,\"lon\":-122.38,\"gs\":250,\"track\":90,\"t\":\"B738\"},"
           "{\"flight\":\"DAL456\",\"hex\":\"def456\",\"alt_baro\":12000,\"seen_pos\":2,\"lat\":37."
           "65,\"lon\":-122.39,\"gs\":260,\"track\":100,\"t\":\"A320\"},"
           "{\"flight\":\"GND789\",\"hex\":\"111111\",\"alt_baro\":0,\"seen_pos\":1,\"lat\":37.63,"
           "\"lon\":-122.38,\"gs\":0,\"track\":0,\"t\":\"C172\"}"
           "],\"now\":%lld}",
           nowMs);
  esp_http_client_event_t ev{};
  size_t off = 0;
  char chunk[8];
  while (off < strlen(json)) {
    size_t n = strlen(json) - off;
    if (n > 7)
      n = 7;
    memcpy(chunk, json + off, n);
    ev.event_id = HTTP_EVENT_ON_DATA;
    ev.data = chunk;
    ev.data_len = n;
    feedEvent(&ev);
    off += n;
  }
  ev.event_id = HTTP_EVENT_ON_FINISH;
  ev.data = nullptr;
  ev.data_len = 0;
  feedEvent(&ev);
  int bi = -1;
  for (int i = 0; i < g_candidateCount; i++)
    if (bi < 0 || g_candidates[i].result.localDist < g_candidates[bi].result.localDist)
      bi = i;
  if (bi >= 0)
    Serial.printf("SELFTEST OK callsign=%s distance_nm=%.1f nowMs=%lld\n",
                  g_candidates[bi].result.callsign, (double)g_candidates[bi].result.localDist,
                  (long long)g_feed.nowMs);
  else
    Serial.printf("SELFTEST FAIL nowMs=%lld\n", (long long)g_feed.nowMs);
  memset(&g_feed, 0, sizeof g_feed);
  g_candidateCount = 0;
}
