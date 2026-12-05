/*
  CYD Fun Weather + WiFi Security Scanner (hardened)
  Board:     ESP32 Dev Module (esp32 core 2.0.17)
  Libraries: TFT_eSPI, ArduinoJson (v7)
  Controls:  press the BOOT button to switch screens
  Files:     secrets.h (WiFi login, coordinates) and root_ca.h (pinned root CA)
             must sit in the same folder as this sketch

  Screen 1: animated weather (sun, moon, clouds, rain, snow, storms, fog)
            with a background that changes by condition and day/night
  Screen 2: passive WiFi scan, color-coded by encryption strength
            (only lists networks the radio can already see; no attacks)
*/

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <TFT_eSPI.h>
#include <math.h>

#include "secrets.h"   // WiFi login + home coordinates (keep OUT of GitHub)
#include "root_ca.h"   // root certificate used to verify the weather server

// ---------- EDIT THESE ----------
const char* CITY_NAME = "Nevada";
const bool  USE_FAHRENHEIT = true;  // false = Celsius, km/h

// 0 = encrypted but server identity NOT verified (use while testing)
// 1 = verify the server's certificate against root_ca.h (recommended)
#define VERIFY_TLS 0
// --------------------------------

const unsigned long WEATHER_INTERVAL = 15UL * 60UL * 1000UL;  // 15 min
const unsigned long SCAN_INTERVAL    = 15UL * 1000UL;         // 15 sec
const int BTN_PIN = 0;

const int ICON_W = 140, ICON_H = 120, ICON_X = 8, ICON_Y = 44;

TFT_eSPI tft = TFT_eSPI();
TFT_eSprite spr = TFT_eSprite(&tft);

struct Weather {
  float temp = 0, hi = 0, lo = 0, wind = 0;
  int humidity = 0, code = 0;
  bool isDay = true, valid = false;
} wx;

enum Kind { K_CLEAR, K_PARTLY, K_CLOUDY, K_FOG, K_RAIN, K_SNOW, K_STORM };

int screenNum = 0;  // 0 = weather, 1 = wifi scan
bool needRedraw = true;
unsigned long lastWeather = 0, lastScan = 0, lastPress = 0, lastFrame = 0;
unsigned int frame = 0;
uint16_t iconBg[ICON_H];
uint8_t topC[3], botC[3];

// ---------- helpers ----------
Kind kindFromCode(int c) {
  if (c == 0) return K_CLEAR;
  if (c <= 2) return K_PARTLY;
  if (c == 3) return K_CLOUDY;
  if (c == 45 || c == 48) return K_FOG;
  if ((c >= 51 && c <= 67) || (c >= 80 && c <= 82)) return K_RAIN;
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return K_SNOW;
  if (c >= 95) return K_STORM;
  return K_CLOUDY;
}

const char* weatherText(int c) {
  if (c == 0) return "Clear";
  if (c <= 2) return "Partly cloudy";
  if (c == 3) return "Overcast";
  if (c == 45 || c == 48) return "Fog";
  if (c >= 51 && c <= 57) return "Drizzle";
  if (c >= 61 && c <= 67) return "Rain";
  if (c >= 71 && c <= 77) return "Snow";
  if (c >= 80 && c <= 82) return "Showers";
  if (c == 85 || c == 86) return "Snow showers";
  if (c >= 95) return "Thunderstorm";
  return "Unknown";
}

void setGrad(int r1, int g1, int b1, int r2, int g2, int b2, float s) {
  topC[0] = r1 * s; topC[1] = g1 * s; topC[2] = b1 * s;
  botC[0] = r2 * s; botC[1] = g2 * s; botC[2] = b2 * s;
}

uint16_t gradColor(int y) {
  float t = constrain(y, 0, 239) / 239.0f;
  uint8_t r = topC[0] + ((int)botC[0] - (int)topC[0]) * t;
  uint8_t g = topC[1] + ((int)botC[1] - (int)topC[1]) * t;
  uint8_t b = topC[2] + ((int)botC[2] - (int)topC[2]) * t;
  return tft.color565(r, g, b);
}

uint16_t cardColor() {
  return tft.color565((topC[0] + botC[0]) * 0.275f,
                      (topC[1] + botC[1]) * 0.275f,
                      (topC[2] + botC[2]) * 0.275f);
}

// background colors by condition and day/night
void applyMood() {
  Kind k = kindFromCode(wx.code);
  bool d = wx.isDay;
  switch (k) {
    case K_CLEAR:
      if (d) setGrad(40, 120, 230, 140, 205, 250, 1.0f);
      else   setGrad(8, 8, 35, 40, 40, 95, 1.0f);
      break;
    case K_PARTLY:
      if (d) setGrad(60, 130, 220, 150, 200, 240, 1.0f);
      else   setGrad(12, 14, 45, 45, 50, 100, 1.0f);
      break;
    case K_CLOUDY: setGrad(95, 105, 120, 160, 168, 180, d ? 1.0f : 0.5f); break;
    case K_FOG:    setGrad(120, 125, 130, 175, 178, 182, d ? 1.0f : 0.55f); break;
    case K_RAIN:   setGrad(45, 60, 85, 90, 108, 130, d ? 1.0f : 0.55f); break;
    case K_SNOW:   setGrad(90, 110, 145, 170, 190, 215, d ? 1.0f : 0.55f); break;
    case K_STORM:  setGrad(25, 25, 45, 75, 65, 105, d ? 1.0f : 0.7f); break;
  }
}

int shadowText(const String& s, int x, int y, int font, uint16_t col) {
  tft.setTextColor(tft.color565(10, 20, 40));
  tft.drawString(s, x + 2, y + 2, font);
  tft.setTextColor(col);
  return tft.drawString(s, x, y, font);
}

// ---------- icon drawing (into the sprite) ----------
uint16_t cloudColor() {
  Kind k = kindFromCode(wx.code);
  if (k == K_RAIN || k == K_STORM) return tft.color565(185, 192, 205);
  if (!wx.isDay) return tft.color565(170, 175, 195);
  return TFT_WHITE;
}

void drawCloud(int cx, int cy, uint16_t col, float s) {
  spr.fillCircle(cx - 22 * s, cy + 4 * s, 14 * s, col);
  spr.fillCircle(cx - 4 * s, cy - 8 * s, 20 * s, col);
  spr.fillCircle(cx + 18 * s, cy, 15 * s, col);
  spr.fillRoundRect(cx - 36 * s, cy + 2 * s, 72 * s, 18 * s, 9 * s, col);
}

void drawSun(int cx, int cy, int r) {
  uint16_t rayCol = tft.color565(255, 214, 10);
  uint16_t sunCol = tft.color565(255, 200, 20);
  uint16_t edge   = tft.color565(255, 150, 0);
  float a0 = frame * 0.06f;
  float pulse = sinf(frame * 0.15f) * 2;
  for (int i = 0; i < 8; i++) {
    float a = a0 + i * PI / 4;
    int x1 = cx + cosf(a) * (r + 6);
    int y1 = cy + sinf(a) * (r + 6);
    int x2 = cx + cosf(a) * (r + 15 + pulse);
    int y2 = cy + sinf(a) * (r + 15 + pulse);
    spr.drawLine(x1, y1, x2, y2, rayCol);
    spr.drawLine(x1 + 1, y1, x2 + 1, y2, rayCol);
    spr.drawLine(x1, y1 + 1, x2, y2 + 1, rayCol);
  }
  spr.fillCircle(cx, cy, r, sunCol);
  spr.drawCircle(cx, cy, r, edge);
  spr.fillCircle(cx - r / 3, cy - r / 3, r / 3, tft.color565(255, 235, 120));
}

void drawMoon(int cx, int cy, int r) {
  spr.fillCircle(cx, cy, r, tft.color565(250, 240, 190));
  int by = constrain(cy - r / 4, 0, ICON_H - 1);
  spr.fillCircle(cx + r * 0.45f, cy - r * 0.25f, r * 0.85f, iconBg[by]);
}

void drawStars() {
  static const int sx[] = {12, 40, 118, 100, 24, 126};
  static const int sy[] = {14, 70, 20, 88, 100, 60};
  for (int i = 0; i < 6; i++) {
    if (((frame / 8) + i) % 4 != 0) {
      spr.drawPixel(sx[i], sy[i], TFT_WHITE);
      spr.drawFastHLine(sx[i] - 1, sy[i], 3, TFT_WHITE);
      spr.drawFastVLine(sx[i], sy[i] - 1, 3, TFT_WHITE);
    }
  }
}

void drawRain(int cx, int baseY) {
  uint16_t drop = tft.color565(170, 215, 255);
  for (int i = 0; i < 7; i++) {
    int x = cx - 30 + i * 10;
    int y = baseY + ((frame * 3 + i * 13) % 36);
    if (y < ICON_H - 6) spr.drawLine(x, y, x - 2, y + 6, drop);
  }
}

void drawSnow(int cx, int baseY) {
  for (int i = 0; i < 7; i++) {
    int y = baseY + (((int)(frame * 1.5f) + i * 11) % 36);
    int x = cx - 30 + i * 10 + sinf(frame * 0.1f + i) * 3;
    if (y < ICON_H - 4) spr.fillCircle(x, y, 2, TFT_WHITE);
  }
}

void drawBolt(int cx, int by) {
  if ((frame % 45) < 5) {
    uint16_t c = tft.color565(255, 235, 60);
    spr.fillTriangle(cx + 4, by, cx - 8, by + 20, cx + 2, by + 20, c);
    spr.fillTriangle(cx - 2, by + 16, cx + 10, by + 16, cx - 6, by + 38, c);
  }
}

void drawFog(int cx, int cy) {
  uint16_t c = tft.color565(225, 228, 232);
  for (int i = 0; i < 3; i++) {
    int off = sinf(frame * 0.07f + i * 1.5f) * 8;
    int y = cy + 28 + i * 8;
    spr.drawFastHLine(cx - 34 + off, y, 64, c);
    spr.drawFastHLine(cx - 34 + off, y + 1, 64, c);
  }
}

void drawIcon() {
  for (int y = 0; y < ICON_H; y++) spr.drawFastHLine(0, y, ICON_W, iconBg[y]);

  Kind k = kindFromCode(wx.code);
  int cx = 70, cy = 46;
  int bob = sinf(frame * 0.08f) * 3;

  switch (k) {
    case K_CLEAR:
      if (wx.isDay) drawSun(cx, cy + bob / 2, 26);
      else { drawStars(); drawMoon(cx, cy, 26); }
      break;
    case K_PARTLY:
      if (wx.isDay) drawSun(cx + 20, cy - 14, 18);
      else { drawStars(); drawMoon(cx + 20, cy - 14, 18); }
      drawCloud(cx - 4, cy + 14 + bob, cloudColor(), 1.0f);
      break;
    case K_CLOUDY:
      drawCloud(cx + 18, cy - 8, tft.color565(150, 158, 172), 0.8f);
      drawCloud(cx - 4, cy + 10 + bob, cloudColor(), 1.0f);
      break;
    case K_FOG:
      drawCloud(cx, cy - 4 + bob, cloudColor(), 1.0f);
      drawFog(cx, cy);
      break;
    case K_RAIN:
      drawCloud(cx, cy - 6 + bob, cloudColor(), 1.0f);
      drawRain(cx, cy + 22);
      break;
    case K_SNOW:
      drawCloud(cx, cy - 6 + bob, cloudColor(), 1.0f);
      drawSnow(cx, cy + 22);
      break;
    case K_STORM:
      drawCloud(cx, cy - 8 + bob, tft.color565(140, 145, 165), 1.0f);
      drawRain(cx, cy + 20);
      drawBolt(cx, cy + 14);
      break;
  }
  spr.pushSprite(ICON_X, ICON_Y);
  frame++;
}

// ---------- WiFi ----------
void connectWiFi() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("Connecting to WiFi...", 10, 100, 4);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    delay(250);
  }
}

// certificate checks need the correct date and time
void syncTime() {
  configTime(0, 0, "pool.ntp.org", "time.nist.gov");
  struct tm t;
  getLocalTime(&t, 5000);
}

// ---------- Weather ----------
bool fetchWeather() {
  if (WiFi.status() != WL_CONNECTED) {
    WiFi.reconnect();
    delay(3000);
    if (WiFi.status() != WL_CONNECTED) return false;
  }

  WiFiClientSecure client;
#if VERIFY_TLS
  client.setCACert(OPEN_METEO_ROOT_CA);  // only trust this root CA
#else
  client.setInsecure();  // encrypted but NOT verified: set VERIFY_TLS to 1 once root_ca.h is filled in
#endif

  String url = "https://api.open-meteo.com/v1/forecast?latitude=" + String(LATITUDE, 4) +
               "&longitude=" + String(LONGITUDE, 4) +
               "&current=temperature_2m,relative_humidity_2m,weather_code,wind_speed_10m,is_day" +
               "&daily=temperature_2m_max,temperature_2m_min&forecast_days=1&timezone=auto" +
               "&temperature_unit=" + (USE_FAHRENHEIT ? "fahrenheit" : "celsius") +
               "&wind_speed_unit=" + (USE_FAHRENHEIT ? "mph" : "kmh");

  HTTPClient http;
  http.begin(client, url);
  int status = http.GET();
  bool ok = false;

  if (status == 200) {
    JsonDocument doc;
    if (!deserializeJson(doc, http.getString())) {
      JsonObject cur = doc["current"];
      wx.temp     = cur["temperature_2m"] | 0.0f;
      wx.humidity = cur["relative_humidity_2m"] | 0;
      wx.wind     = cur["wind_speed_10m"] | 0.0f;
      wx.code     = cur["weather_code"] | 0;
      wx.isDay    = (cur["is_day"] | 1) == 1;
      wx.hi       = doc["daily"]["temperature_2m_max"][0] | wx.temp;
      wx.lo       = doc["daily"]["temperature_2m_min"][0] | wx.temp;
      wx.valid = true;
      ok = true;
    }
  }
  http.end();
  return ok;
}

void drawWifiBars(int x, int y) {
  int bars = 0;
  if (WiFi.status() == WL_CONNECTED) {
    int r = WiFi.RSSI();
    bars = r > -55 ? 4 : r > -65 ? 3 : r > -75 ? 2 : 1;
  }
  for (int i = 0; i < 4; i++) {
    int h = 5 + i * 4;
    uint16_t c = (i < bars) ? TFT_WHITE : tft.color565(120, 130, 150);
    tft.fillRect(x + i * 7, y + 16 - h, 5, h, c);
  }
}

void drawCard(int x, int y, int w, const char* label, const String& value) {
  tft.fillRoundRect(x, y, w, 50, 10, cardColor());
  tft.setTextColor(tft.color565(200, 210, 225));
  tft.drawString(label, x + 10, y + 5, 2);
  tft.setTextColor(TFT_WHITE);
  tft.drawString(value, x + 10, y + 21, 4);
}

void drawWeatherStatic() {
  applyMood();
  for (int y = 0; y < 240; y++) tft.drawFastHLine(0, y, 320, gradColor(y));
  for (int y = 0; y < ICON_H; y++) iconBg[y] = gradColor(ICON_Y + y);

  shadowText(CITY_NAME, 12, 8, 4, TFT_WHITE);
  drawWifiBars(288, 8);

  if (!wx.valid) {
    shadowText("No weather data yet", 12, 110, 4, TFT_WHITE);
    return;
  }

  // big temperature
  int t = (int)roundf(wx.temp);
  int w = shadowText(String(t), 160, 46, 6, TFT_WHITE);
  tft.drawCircle(160 + w + 9, 54, 4, TFT_WHITE);
  tft.drawCircle(160 + w + 9, 54, 3, TFT_WHITE);
  shadowText(USE_FAHRENHEIT ? "F" : "C", 160 + w + 17, 50, 4, TFT_WHITE);

  // condition + high/low
  shadowText(weatherText(wx.code), 160, 102, 4, TFT_WHITE);
  String hl = "H:" + String((int)roundf(wx.hi)) + "   L:" + String((int)roundf(wx.lo));
  shadowText(hl, 160, 134, 2, tft.color565(235, 240, 250));

  // info cards
  drawCard(10, 170, 148, "HUMIDITY", String(wx.humidity) + "%");
  tft.fillRoundRect(86, 194, 62, 8, 4, tft.color565(20, 30, 50));
  tft.fillRoundRect(86, 194, max(4, 62 * wx.humidity / 100), 8, 4, tft.color565(90, 200, 255));

  String windStr = String((int)roundf(wx.wind)) + (USE_FAHRENHEIT ? " mph" : " km/h");
  drawCard(166, 170, 144, "WIND", windStr);

  tft.setTextColor(tft.color565(215, 225, 240));
  tft.drawString("BOOT: WiFi scan", 226, 228, 1);
}

// ---------- WiFi scanner ----------
const char* encName(wifi_auth_mode_t t) {
  switch (t) {
    case WIFI_AUTH_OPEN:            return "OPEN";
    case WIFI_AUTH_WEP:             return "WEP";
    case WIFI_AUTH_WPA_PSK:         return "WPA";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WPA/2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-E";
    case WIFI_AUTH_WPA3_PSK:        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:   return "WPA2/3";
    default:                        return "?";
  }
}

uint16_t encColor(wifi_auth_mode_t t) {
  switch (t) {
    case WIFI_AUTH_OPEN:
    case WIFI_AUTH_WEP:             return TFT_RED;      // insecure
    case WIFI_AUTH_WPA_PSK:         return TFT_YELLOW;   // outdated
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA2_WPA3_PSK:   return TFT_CYAN;     // modern
    default:                        return TFT_GREEN;    // WPA2 and similar
  }
}

bool isWeak(wifi_auth_mode_t t) {
  return t == WIFI_AUTH_OPEN || t == WIFI_AUTH_WEP || t == WIFI_AUTH_WPA_PSK;
}

void scanAndDraw() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("Scanning...", 10, 100, 4);

  int n = WiFi.scanNetworks();
  lastScan = millis();

  int idx[40];
  int count = min(n, 40);
  for (int i = 0; i < count; i++) idx[i] = i;
  for (int i = 0; i < count - 1; i++)
    for (int j = 0; j < count - 1 - i; j++)
      if (WiFi.RSSI(idx[j]) < WiFi.RSSI(idx[j + 1])) {
        int t = idx[j]; idx[j] = idx[j + 1]; idx[j + 1] = t;
      }

  int weak = 0;
  for (int i = 0; i < count; i++)
    if (isWeak(WiFi.encryptionType(idx[i]))) weak++;

  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(String(count) + " networks, " + String(weak) + " weak", 6, 4, 2);
  tft.drawString("BOOT: weather", 220, 4, 2);
  tft.drawFastHLine(0, 22, 320, TFT_DARKGREY);

  int rows = min(count, 8);
  for (int i = 0; i < rows; i++) {
    int k = idx[i];
    int y = 28 + i * 26;
    String ssid = WiFi.SSID(k);
    if (ssid.length() == 0) ssid = "(hidden)";
    if (ssid.length() > 17) ssid = ssid.substring(0, 17);

    wifi_auth_mode_t enc = WiFi.encryptionType(k);
    uint16_t col = encColor(enc);
    tft.setTextColor(col, TFT_BLACK);
    tft.drawString(ssid, 6, y, 2);
    tft.drawString(encName(enc), 190, y, 2);

    // signal strength bar
    int w = map(constrain(WiFi.RSSI(k), -95, -35), -95, -35, 3, 48);
    tft.drawRoundRect(262, y + 4, 48, 8, 3, TFT_DARKGREY);
    tft.fillRoundRect(262, y + 4, w, 8, 3, col);
  }
  WiFi.scanDelete();
}

// ---------- Arduino ----------
void setup() {
  Serial.begin(115200);
  pinMode(BTN_PIN, INPUT_PULLUP);
  pinMode(21, OUTPUT);
  digitalWrite(21, HIGH);  // backlight

  tft.init();
  tft.setRotation(1);  // landscape, 320x240
  tft.fillScreen(TFT_BLACK);

  spr.setColorDepth(16);
  spr.createSprite(ICON_W, ICON_H);

  connectWiFi();
  syncTime();
  if (fetchWeather()) lastWeather = millis();
  needRedraw = true;
}

void loop() {
  // button toggles screens
  if (digitalRead(BTN_PIN) == LOW && millis() - lastPress > 300) {
    lastPress = millis();
    screenNum = !screenNum;
    needRedraw = true;
    lastScan = 0;
  }

  if (screenNum == 0) {
    if (millis() - lastWeather > WEATHER_INTERVAL) {
      if (fetchWeather()) { lastWeather = millis(); needRedraw = true; }
      else lastWeather = millis() - WEATHER_INTERVAL + 60000;  // retry in 1 min
    }
    if (needRedraw) { drawWeatherStatic(); needRedraw = false; }
    if (wx.valid && millis() - lastFrame > 40) {
      lastFrame = millis();
      drawIcon();  // animation frame
    }
  } else {
    if (needRedraw || millis() - lastScan > SCAN_INTERVAL) {
      scanAndDraw();
      needRedraw = false;
    }
  }
  delay(5);
}
