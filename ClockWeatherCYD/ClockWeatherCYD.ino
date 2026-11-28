// ClockWeatherCYD v0.2 — ESP32-2432S028R (CYD)
// Setup AP password: generated browser password shown on the Settings screen.
#include <WiFi.h>
#include <PubSubClient.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <time.h>
#include "mqtt_display.h"

static const char *AP_NAME = "CYD-Clock-Setup";
#if __has_include("config.local.h")
#include "config.local.h"
#else
#include "config.example.h"
#endif
static constexpr uint32_t MQTT_RETRY_MS = 10000;
WiFiClient mqttTransport;
PubSubClient mqtt(mqttTransport);
uint32_t lastMqttAttemptMs = 0;
char mqttClientId[24];
static constexpr uint32_t SETUP_AP_DELAY_MS = 60000;
uint32_t lastHomeConnectionMs = 0;
uint32_t lastApAttemptMs = 0;
bool setupApRunning = false;
static const char *SETUP_USER = "admin";
static constexpr uint32_t WEATHER_INTERVAL_MS = 15UL * 60UL * 1000UL;
static constexpr int BACKLIGHT_PIN = 21;
static constexpr uint32_t BACKLIGHT_PWM_HZ = 5000;
static constexpr uint8_t BACKLIGHT_PWM_BITS = 8;
static constexpr uint16_t BG = 0x0861, PANEL = 0x10A2, WHITE = 0xFFFF;
static constexpr uint16_t MUTED = 0x9CF3, CYAN = 0x4DFF, ORANGE = 0xFD20, GREEN = 0x5EAC;
static constexpr int AQI_NORMAL_MAX = 50, AQI_BAD_MAX = 150;
static constexpr uint16_t AQI_HAZARD_COLOR = 0xF800;
// CYD XPT2046 touch uses a separate SPI bus. Adjust bounds if taps do not align.
static constexpr int TOUCH_SCLK = 25, TOUCH_MISO = 39, TOUCH_MOSI = 32;
static constexpr int TOUCH_CS = 33, TOUCH_IRQ = 36;
static constexpr int TOUCH_X_MIN = 200, TOUCH_X_MAX = 3900;
static constexpr int TOUCH_Y_MIN = 200, TOUCH_Y_MAX = 3900;
static constexpr uint32_t TOUCH_DEBOUNCE_MS = 220;

enum DisplayPage { PAGE_CLOCK, PAGE_WEATHER, PAGE_STOPWATCH, PAGE_SETTINGS };
DisplayPage currentPage = PAGE_CLOCK;
bool stopwatchRunning = false;
uint32_t stopwatchAccumulatedMs = 0, stopwatchStartedMs = 0;
uint32_t lastStopwatchDrawMs = 0, lastTouchMs = 0;
bool touchWasDown = false;
bool clockRenderValid = false, stopwatchRenderValid = false;
String lastClockPrefix, lastClockSeconds, lastClockDate;
String lastStopwatchParts[3];
int lastStopwatchFont = 0;
float roomTemperature = NAN, roomHumidity = NAN;
float nextHourTemp[3] = {NAN, NAN, NAN};
int nextHourCode[3] = {-1, -1, -1};
String nextHourLabel[3] = {"--:--", "--:--", "--:--"};

TFT_eSPI tft;
SPIClass touchSpi(VSPI);
WebServer server(80);
Preferences prefs;
String wifiSsid, wifiPassword, city = "Set location", tzOffset = "0";
String setupPassword;
float latitude = 0.0f, longitude = 0.0f;
float temperature = NAN, humidity = NAN;
float feelsLike = NAN, windSpeed = NAN, currentRain = NAN;
float pm25 = NAN;
int currentAqi = -1;
int currentCode = -1;
float dayHigh[4] = {NAN, NAN, NAN, NAN};
float dayLow[4] = {NAN, NAN, NAN, NAN};
int dayCode[4] = {-1, -1, -1, -1};
String dayLabel[4] = {"--", "--", "--", "--"};
uint8_t displayBrightness = 180;
String weatherStatus = "Waiting for Wi-Fi";
uint32_t lastWeatherMs = 0, lastDrawMs = 0;
uint32_t lastWeatherSuccessMs = 0;
bool hasWeatherSuccess = false;
bool timeConfigured = false;

String pageHtml() {
  String h = F("<!doctype html><html><meta name='viewport' content='width=device-width,initial-scale=1'><title>CYD Clock Setup</title><style>body{font:16px system-ui;background:#101827;color:#eef;padding:20px;max-width:480px;margin:auto}input{box-sizing:border-box;width:100%;padding:12px;margin:5px 0 14px;border-radius:8px;border:0}button{padding:13px;background:#22b8cf;border:0;border-radius:8px;width:100%;font-weight:bold}small{color:#abc}</style><h2>Clock & Weather setup</h2><form method='POST' action='/save'>");
  h += F("<label>Wi-Fi network (2.4 GHz)</label><input name='ssid' required maxlength='32' value='"); h += wifiSsid; h += F("'><label>Wi-Fi password (leave blank to keep current)</label><input type='password' name='password' maxlength='64' value='");
  h += F("'><label>City / place label</label><input name='city' maxlength='32' value='"); h += city;
  h += F("'><label>Latitude</label><input name='lat' type='number' step='0.0001' min='-90' max='90' value='"); h += String(latitude, 4);
  h += F("'><label>Longitude</label><input name='lon' type='number' step='0.0001' min='-180' max='180' value='"); h += String(longitude, 4);
  h += F("'><label>UTC offset in hours (e.g. 7 or -5)</label><input name='tz' type='number' step='0.25' min='-12' max='14' value='"); h += tzOffset;
  h += F("'><small>Weather uses Open-Meteo (no API key). Save restarts Wi-Fi; the page is also available at /settings on the home network.</small><p><button>Save settings</button></p></form></html>");
  return h;
}

bool requireSetupAuth() {
  if (server.authenticate(SETUP_USER, setupPassword.c_str())) return true;
  server.requestAuthentication(BASIC_AUTH, "CYD Clock Settings");
  return false;
}

void handleSettings() {
  if (!requireSetupAuth()) return;
  server.send(200, "text/html", pageHtml());
}
void handleSave() {
  if (!requireSetupAuth()) return;
  String ssid = server.arg("ssid"); ssid.trim();
  float lat = server.arg("lat").toFloat(), lon = server.arg("lon").toFloat();
  if (ssid.isEmpty() || lat < -90 || lat > 90 || lon < -180 || lon > 180) {
    server.send(400, "text/plain", "Please enter a Wi-Fi name and valid coordinates."); return;
  }
  wifiSsid = ssid;
  if (server.hasArg("password") && !server.arg("password").isEmpty()) wifiPassword = server.arg("password");
  city = server.arg("city"); city.trim();
  if (city.isEmpty()) city = "Weather";
  latitude = lat; longitude = lon; tzOffset = server.arg("tz");
  if (tzOffset.isEmpty() || tzOffset.toFloat() < -12 || tzOffset.toFloat() > 14) tzOffset = "0";
  prefs.begin("clockwx", false);
  prefs.putString("ssid", wifiSsid); prefs.putString("pass", wifiPassword); prefs.putString("city", city);
  prefs.putFloat("lat", latitude); prefs.putFloat("lon", longitude); prefs.putString("tz", tzOffset);
  prefs.end();
  server.send(200, "text/html", "<meta name='viewport' content='width=device-width'><h2>Saved.</h2><p>Device is reconnecting. Refresh the display in about 20 seconds.</p>");
  delay(700); ESP.restart();
}

float jsonScalar(const String &body, const String &key, int start = 0) {
  String token = "\"" + key + "\""; int p = body.indexOf(token, start);
  if (p < 0) return NAN;
  p = body.indexOf(':', p + token.length()); if (p < 0) return NAN; ++p;
  while (p < (int)body.length() && (body[p] == ' ' || body[p] == '\"')) ++p;
  int e = p; while (e < (int)body.length() && (isDigit(body[e]) || body[e] == '-' || body[e] == '+' || body[e] == '.')) ++e;
  return e == p ? NAN : body.substring(p, e).toFloat();
}
float jsonArrayItem(const String &body, const String &key, int index, int start = 0) {
  String token = "\"" + key + "\""; int p = body.indexOf(token, start);
  if (p < 0) return NAN; p = body.indexOf('[', p); if (p < 0) return NAN; ++p;
  for (int n = 0; n <= index; ++n) {
    while (p < (int)body.length() && (body[p] == ' ' || body[p] == ',')) ++p;
    if (p >= (int)body.length() || body[p] == ']') return NAN;
    int e = p; while (e < (int)body.length() && (isDigit(body[e]) || body[e] == '-' || body[e] == '+' || body[e] == '.')) ++e;
    if (e == p) return NAN;
    float value = body.substring(p, e).toFloat(); if (n == index) return value; p = e;
  }
  return NAN;
}
String jsonArrayStringItem(const String &body, const String &key, int index, int start = 0) {
  String token = "\"" + key + "\""; int p = body.indexOf(token, start);
  if (p < 0) return ""; p = body.indexOf('[', p); if (p < 0) return ""; ++p;
  for (int n = 0; n <= index; ++n) {
    while (p < (int)body.length() && (body[p] == ' ' || body[p] == ',')) ++p;
    if (p >= (int)body.length() || body[p] != '\"') return "";
    int e = body.indexOf('\"', p + 1); if (e < 0) return "";
    if (n == index) return body.substring(p + 1, e);
    p = e + 1;
  }
  return "";
}
String condition(int code) {
  if (code == 0) return "Clear"; if (code == 1 || code == 2) return "Partly cloudy"; if (code == 3) return "Cloudy";
  if (code == 45 || code == 48) return "Fog"; if (code >= 51 && code <= 67) return "Drizzle/rain";
  if (code >= 71 && code <= 77) return "Snow"; if (code >= 80 && code <= 82) return "Showers";
  if (code >= 95) return "Thunderstorm"; return "Weather";
}
String briefCondition(int code) {
  if (code == 0) return "Clear";
  if (code == 1 || code == 2) return "Partly";
  if (code == 3) return "Cloudy";
  if (code == 45 || code == 48) return "Fog";
  if (code >= 51 && code <= 67) return "Rain";
  if (code >= 71 && code <= 77) return "Snow";
  if (code >= 80 && code <= 82) return "Showers";
  if (code >= 95) return "Storm";
  return "--";
}

void fetchWeather() {
  if (WiFi.status() != WL_CONNECTED) { weatherStatus = "Wi-Fi disconnected"; return; }
  HTTPClient http;
  String url = "https://api.open-meteo.com/v1/forecast?latitude=" + String(latitude, 4) + "&longitude=" + String(longitude, 4) + "&current=temperature_2m,relative_humidity_2m,apparent_temperature,precipitation,weather_code,wind_speed_10m&hourly=temperature_2m,weather_code&forecast_hours=4&daily=weather_code,temperature_2m_max,temperature_2m_min&forecast_days=4&timezone=auto";
  http.setTimeout(12000);
  if (!http.begin(url)) { weatherStatus = "Weather request failed"; return; }
  int status = http.GET();
  if (status == HTTP_CODE_OK) {
    String body = http.getString(); int current = body.indexOf("\"current\"");

    temperature = jsonScalar(body, "temperature_2m", current);
    humidity = jsonScalar(body, "relative_humidity_2m", current);
    feelsLike = jsonScalar(body, "apparent_temperature", current);
    currentRain = jsonScalar(body, "precipitation", current);
    windSpeed = jsonScalar(body, "wind_speed_10m", current);
    float rawCurrentCode = jsonScalar(body, "weather_code", current);
    currentCode = isnan(rawCurrentCode) ? -1 : (int)rawCurrentCode;

    int hourly = body.indexOf("\"hourly\"");
    for (int i = 0; i < 3; ++i) {
      int forecastIndex = i + 1;
      nextHourTemp[i] = jsonArrayItem(body, "temperature_2m", forecastIndex, hourly);
      float code = jsonArrayItem(body, "weather_code", forecastIndex, hourly);
      nextHourCode[i] = isnan(code) ? -1 : (int)code;
      String isoTime = jsonArrayStringItem(body, "time", forecastIndex, hourly);
      int t = isoTime.indexOf('T');
      nextHourLabel[i] = t >= 0 ? isoTime.substring(t + 1, t + 6) : "--:--";
    }

    int daily = body.indexOf("\"daily\"");
    for (int i = 0; i < 4; ++i) {
      dayHigh[i] = jsonArrayItem(body, "temperature_2m_max", i, daily);
      dayLow[i] = jsonArrayItem(body, "temperature_2m_min", i, daily);
      float code = jsonArrayItem(body, "weather_code", i, daily);
      dayCode[i] = isnan(code) ? -1 : (int)code;
      String date = jsonArrayStringItem(body, "time", i, daily);
      dayLabel[i] = date.length() >= 10 ? date.substring(5, 10) : "--";
    }
    weatherStatus = isnan(temperature) ? "Weather data unavailable" : condition(currentCode);
    if (!isnan(temperature)) { lastWeatherSuccessMs = millis(); hasWeatherSuccess = true; }
    Serial.printf("Weather OK: now %.1f C RH %.0f%%\n", temperature, humidity);
  } else {
    weatherStatus = "Weather HTTP " + String(status);
    Serial.printf("Weather request failed: HTTP %d\n", status);
  }
  http.end();
}

void fetchAirQuality() {
  if (WiFi.status() != WL_CONNECTED) return;
  HTTPClient http;
  String url = "https://air-quality-api.open-meteo.com/v1/air-quality?latitude=" + String(latitude, 4) + "&longitude=" + String(longitude, 4) + "&current=pm2_5,us_aqi&timezone=auto";
  http.setTimeout(12000);
  if (!http.begin(url)) { Serial.println("Air quality request could not start"); return; }
  int status = http.GET();
  if (status == HTTP_CODE_OK) {
    String body = http.getString();
    int current = body.indexOf("\"current\"");
    pm25 = jsonScalar(body, "pm2_5", current);
    float rawAqi = jsonScalar(body, "us_aqi", current);
    currentAqi = isnan(rawAqi) ? -1 : (int)rawAqi;
    Serial.printf("Air quality: US AQI %d, PM2.5 %.1f ug/m3\n", currentAqi, pm25);
  } else {
    Serial.printf("Air quality request failed: HTTP %d\n", status);
  }
  http.end();
}

void drawClock() {
  struct tm tmNow;
  char clockText[8] = "--:--", secondsText[4] = "--", dateText[20] = "Waiting for net";
  if (getLocalTime(&tmNow, 10)) {
    strftime(clockText, sizeof(clockText), "%H:%M", &tmNow);
    strftime(secondsText, sizeof(secondsText), "%S", &tmNow);
    strftime(dateText, sizeof(dateText), "%a, %d %b", &tmNow);
  }

  const String mainTime = clockText;
  const String seconds = String(":") + secondsText;
  const String date = dateText;
  constexpr int CLOCK_X = 11, CLOCK_Y = 63, DIVIDER_X = 232;
  constexpr int SECONDS_FONT = 4, SECONDS_GAP = 2;
  const int availableWidth = DIVIDER_X - 5 - CLOCK_X;
  const int clockFont = tft.textWidth(mainTime, 7) + SECONDS_GAP + tft.textWidth(seconds, SECONDS_FONT) <= availableWidth ? 7 : 6;
  const int mainWidth = tft.textWidth(mainTime, clockFont);
  const int secondsWidth = tft.textWidth(seconds, SECONDS_FONT);
  const int clockBlockWidth = mainWidth + SECONDS_GAP + secondsWidth;
  const int clockStartX = CLOCK_X + max(0, (availableWidth - clockBlockWidth) / 2);
  const int secondsX = clockStartX + mainWidth + SECONDS_GAP;
  constexpr int secondsY = 90;

  if (!clockRenderValid) {
    tft.fillRect(8, 44, 224, 120, BG);
    tft.setTextColor(CYAN, BG);
    tft.drawString("LOCAL TIME", 128, 150, 1);
    tft.drawFastVLine(DIVIDER_X, 45, 91, PANEL);
    lastClockPrefix = "";
    lastClockSeconds = "";
    lastClockDate = "";
    clockRenderValid = true;
  }

  if (mainTime != lastClockPrefix) {
    tft.fillRect(clockStartX - 3, CLOCK_Y - 1, mainWidth + 5, 52, BG);
    tft.setTextColor(WHITE, BG);
    tft.drawString(mainTime, clockStartX, CLOCK_Y, clockFont);
    lastClockPrefix = mainTime;
  }
  if (seconds != lastClockSeconds) {
    tft.fillRect(secondsX - 1, secondsY - 2, tft.textWidth(seconds, SECONDS_FONT) + 3, 30, BG);
    tft.setTextColor(WHITE, BG);
    tft.drawString(seconds, secondsX, secondsY, SECONDS_FONT);
    lastClockSeconds = seconds;
  }
  if (date != lastClockDate) {
    const int dateClearWidth = max(tft.textWidth(date, 2), tft.textWidth(lastClockDate, 2)) + 4;
    tft.fillRect(11, 138, dateClearWidth, 20, BG);
    tft.setTextColor(0xFCAC, BG);
    tft.drawString(date, 12, 140, 2);
    lastClockDate = date;
  }
}

String fitText(String value, int maxWidth, int font) {
  if (tft.textWidth(value, font) <= maxWidth) return value;
  while (value.length() && tft.textWidth(value + "...", font) > maxWidth) value.remove(value.length() - 1);
  return value + "...";
}

uint16_t aqiDisplayColor(int aqi) {
  if (aqi < 0) return MUTED;
  if (aqi <= AQI_NORMAL_MAX) return GREEN;
  if (aqi <= AQI_BAD_MAX) return ORANGE;
  return AQI_HAZARD_COLOR;
}

void drawWeatherIcon(int x, int y, int code, uint16_t background) {
  if (code < 0) { tft.setTextColor(MUTED, background); tft.drawString("?", x + 7, y + 4, 2); return; }
  bool cloudy = code != 0;
  bool rain = (code >= 51 && code <= 67) || (code >= 80 && code <= 82) || code >= 95;
  bool snow = code >= 71 && code <= 77;
  if (code <= 2) {
    tft.fillCircle(x + 10, y + 9, 6, ORANGE);
    tft.drawLine(x + 10, y, x + 10, y + 2, ORANGE);
    tft.drawLine(x + 1, y + 9, x + 3, y + 9, ORANGE);
    tft.drawLine(x + 17, y + 9, x + 19, y + 9, ORANGE);
    tft.drawLine(x + 10, y + 16, x + 10, y + 18, ORANGE);
  }
  if (cloudy) {
    tft.fillCircle(x + 10, y + 13, 5, WHITE);
    tft.fillCircle(x + 17, y + 11, 6, WHITE);
    tft.fillRoundRect(x + 5, y + 13, 21, 7, 3, WHITE);
  }
  if (rain || snow) {
    uint16_t color = snow ? WHITE : CYAN;
    for (int i = 0; i < 3; ++i) {
      int dropX = x + 9 + i * 7;
      tft.drawLine(dropX, y + 22, dropX - (snow ? 1 : 2), y + 25, color);
    }
  }
}

void drawWeather() {
  // Clear only the right rail so the clock divider at x=232 remains intact.
  // This region also erases the previous AQI value before redrawing it.
  tft.fillRect(245, 44, 65, 132, BG);
  tft.setTextColor(CYAN, BG);
  tft.drawString("ROOM", 255, 50, 1);
  tft.setTextColor(WHITE, BG);
  String roomTempText = (isnan(roomTemperature) ? String("--.-C") : String(roomTemperature, 1) + "C");
  String roomHumidityText = "RH " + (isnan(roomHumidity) ? String("--%") : String((int)roundf(roomHumidity)) + " %");
  tft.drawString(roomTempText, 255, 60, 2);
  tft.drawString(roomHumidityText, 255, 80, 2);

  // Keep separators between rows, not through the Font2 glyphs.
  tft.drawFastHLine(233, 100, 76, PANEL);
  tft.setTextColor(CYAN, BG);
  tft.drawString("WEATHER", 255, 105, 1);
  tft.setTextColor(WHITE, BG);
  String tempValue = isnan(temperature) ? "--.-C" : String(temperature, 1) + "C";
  String humidityValue = isnan(humidity) ? "--%" : String((int)humidity) + " %";
  tft.drawString(tempValue, 255, 115, 2);
  tft.drawString(humidityValue, 255, 135, 2);
  String aqiValue = currentAqi < 0 ? "AQI --" : "AQI " + String(currentAqi);
  tft.setTextColor(aqiDisplayColor(currentAqi), BG);
  tft.drawString(aqiValue, 255, 155, 2);

  tft.drawFastHLine(8, 153, 304, PANEL);
  tft.setTextColor(CYAN, BG);
  tft.drawString("NEXT 3 HOURS", 12, 180, 1);
  tft.fillRoundRect(7, 194, 304, 40, 6, PANEL);
  static const int columnX[] = {7, 108, 209};
  static const int labelX[] = {12, 113, 217};
  for (int i = 0; i < 3; ++i) {
    const int x = columnX[i];
    if (i > 0) tft.drawFastVLine(x, 199, 30, BG);
    tft.setTextColor(MUTED, PANEL);
    tft.drawString(nextHourLabel[i], labelX[i], 208, 1);
    drawWeatherIcon(x + 35, 201, nextHourCode[i], PANEL);
    String forecastTemp = isnan(nextHourTemp[i]) ? "--C" : String((int)roundf(nextHourTemp[i])) + "C";
    tft.setTextColor(WHITE, PANEL);
    tft.drawString(forecastTemp, x + 64, 208, 2);
  }
}

void drawFullWeather() {
  tft.setTextColor(CYAN, BG); tft.drawString(fitText(city, 200, 2), 12, 47, 2);
  tft.setTextColor(MUTED, BG); tft.drawRightString(weatherStatus, 307, 49, 1);
  tft.fillRoundRect(10, 67, 300, 65, 8, PANEL);
  drawWeatherIcon(20, 81, currentCode, PANEL);
  tft.setTextColor(WHITE, PANEL);
  String nowTemp = isnan(temperature) ? "--.- C" : String(temperature, 1) + " C";
  tft.drawString(nowTemp, 52, 75, 4);
  tft.setTextColor(MUTED, PANEL); tft.drawString(condition(currentCode), 53, 108, 2);
  tft.setTextColor(WHITE, PANEL);
  String details = "Feels " + (isnan(feelsLike) ? String("--") : String(feelsLike, 1)) + "C | RH " + (isnan(humidity) ? String("--") : String((int)humidity)) + "%";
  tft.drawString(fitText(details, 166, 1), 139, 79, 1);
  String wind = "Wind " + (isnan(windSpeed) ? String("--") : String(windSpeed, 0)) + " km/h";
  tft.drawString(wind, 139, 96, 1);
  String rain = "Rain " + (isnan(currentRain) ? String("--") : String(currentRain, 1)) + " mm";
  tft.drawString(rain, 139, 113, 1);
  tft.setTextColor(CYAN, BG); tft.drawString("4-DAY FORECAST", 12, 140, 1);
  for (int i = 0; i < 4; ++i) {
    const int x = 10 + i * 76;
    tft.fillRoundRect(x, 155, 70, 77, 6, PANEL);
    tft.setTextColor(WHITE, PANEL);
    tft.drawCentreString(dayLabel[i], x + 35, 161, 1);
    drawWeatherIcon(x + 23, 177, dayCode[i], PANEL);
    String high = isnan(dayHigh[i]) ? "--" : String((int)roundf(dayHigh[i])) + "C";
    String low = isnan(dayLow[i]) ? "--" : String((int)roundf(dayLow[i])) + "C";
    tft.setTextColor(ORANGE, PANEL); tft.drawCentreString("H " + high, x + 35, 205, 1);
    tft.setTextColor(CYAN, PANEL); tft.drawCentreString("L " + low, x + 35, 218, 1);
  }
}

void setBrightness(uint8_t level, bool save) {
  displayBrightness = level;
  ledcWrite(BACKLIGHT_PIN, displayBrightness);
  if (save) {
    prefs.begin("clockwx", false); prefs.putUChar("bright", displayBrightness); prefs.end();
  }
}

void drawBrightnessControl() {
  const int x = 14, y = 169, w = 292;
  tft.setTextColor(CYAN, BG); tft.drawString("DISPLAY BRIGHTNESS", 12, 157, 1);
  tft.fillRoundRect(x, y, w, 20, 8, PANEL);
  int fillW = map((int)displayBrightness, 20, 255, 0, w);
  tft.fillRoundRect(x, y, fillW, 20, 8, CYAN);
  tft.fillCircle(x + fillW, y + 10, 8, WHITE);
  tft.setTextColor(MUTED, BG); tft.drawString("DIM", x, 186, 1);
  tft.drawRightString(String(map((int)displayBrightness, 20, 255, 8, 100)) + "%", x + w, 186, 1);
}

uint32_t stopwatchElapsedMs(uint32_t now) {
  return stopwatchAccumulatedMs + (stopwatchRunning ? now - stopwatchStartedMs : 0);
}

void drawTabs() {
  static const char *names[] = {"CLOCK", "WEATHER", "TIMER", "SETTINGS"};
  static const int x[] = {3, 82, 161, 240};
  for (int i = 0; i < 4; ++i) {
    uint16_t color = currentPage == i ? CYAN : PANEL;
    tft.fillRoundRect(x[i], 4, 76, 30, 7, color);
    tft.setTextColor(currentPage == i ? BG : WHITE, color);
    tft.drawCentreString(names[i], x[i] + 38, 15, 1);
  }
}

void drawStopwatchSpinner() {
  static uint8_t frame = 0;
  static const int8_t dx[8] = {0, 1, 1, 1, 0, -1, -1, -1};
  static const int8_t dy[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
  const int cx = 287, cy = 116;
  tft.fillCircle(cx, cy, 10, BG);
  tft.drawCircle(cx, cy, 9, MUTED);
  for (int i = 0; i < 8; ++i) {
    int spoke = (i + frame) & 7;
    uint16_t color = i == 0 ? CYAN : PANEL;
    tft.drawLine(cx + dx[spoke] * 2, cy + dy[spoke] * 2,
                 cx + dx[spoke] * 7, cy + dy[spoke] * 7, color);
  }
  if (stopwatchRunning) frame = (frame + 1) & 7;
}

void drawStopwatchTime() {
  uint32_t elapsed = stopwatchElapsedMs(millis());
  uint32_t seconds = (elapsed / 1000UL) % 60UL;
  uint32_t minutes = (elapsed / 60000UL) % 60UL;
  uint32_t hours = elapsed / 3600000UL;
  char value[24];
  snprintf(value, sizeof(value), "%02lu:%02lu:%02lu",
           (unsigned long)hours, (unsigned long)minutes,
           (unsigned long)seconds);
  String display = value;
  const int font = tft.textWidth(value, 6) <= 300 ? 6 : 4;
  int c1 = display.indexOf(':');
  int c2 = display.indexOf(':', c1 + 1);
  String parts[3] = {
    display.substring(0, c1),
    display.substring(c1 + 1, c2),
    display.substring(c2 + 1)
  };
  int totalWidth = tft.textWidth(display, font);
  int startX = 160 - totalWidth / 2;
  bool fullRedraw = !stopwatchRenderValid || font != lastStopwatchFont ||
                    parts[0].length() != lastStopwatchParts[0].length();
  tft.setTextColor(WHITE, BG);
  if (fullRedraw) {
    tft.fillRect(8, 86, 304, 58, BG);
    for (int i = 0; i < 3; ++i) lastStopwatchParts[i] = "";
    String beforeMinute = parts[0] + ":";
    String beforeSecond = beforeMinute + parts[1] + ":";
    tft.drawString(":", startX + tft.textWidth(parts[0], font), 88, font);
    tft.drawString(":", startX + tft.textWidth(beforeMinute + parts[1], font), 88, font);
    lastStopwatchFont = font;
    stopwatchRenderValid = true;
  }
  String prefixes[3] = {
    "",
    parts[0] + ":",
    parts[0] + ":" + parts[1] + ":"
  };
  for (int i = 0; i < 3; ++i) {
    if (parts[i] == lastStopwatchParts[i]) continue;
    int x = startX + tft.textWidth(prefixes[i], font);
    int width = tft.textWidth(parts[i], font);
    tft.fillRect(x, 86, width, 58, BG);
    tft.drawString(parts[i], x, 88, font);
    lastStopwatchParts[i] = parts[i];
  }
  drawStopwatchSpinner();
}

void drawStopwatchControls() {
  tft.fillRoundRect(19, 166, 136, 52, 8, stopwatchRunning ? ORANGE : GREEN);
  tft.fillRoundRect(165, 166, 136, 52, 8, PANEL);
  tft.setTextColor(BG, stopwatchRunning ? ORANGE : GREEN);
  tft.drawCentreString(stopwatchRunning ? "PAUSE" : "START", 87, 182, 2);
  tft.setTextColor(WHITE, PANEL);
  tft.drawCentreString("RESET", 233, 182, 2);
}

void drawSettingsPage() {
  tft.setTextColor(CYAN, BG); tft.drawString("DEVICE SETTINGS", 12, 50, 2);
  tft.setTextColor(MUTED, BG); tft.drawString("Place", 12, 83, 2);
  tft.setTextColor(WHITE, BG); tft.drawRightString(fitText(city, 206, 2), 307, 83, 2);
  tft.setTextColor(MUTED, BG); tft.drawString("UTC offset", 12, 111, 2);
  tft.setTextColor(WHITE, BG); tft.drawRightString(tzOffset + " hours", 307, 111, 2);
  bool connected = WiFi.status() == WL_CONNECTED;
  tft.setTextColor(MUTED, BG); tft.drawString("Wi-Fi", 12, 139, 2);
  tft.setTextColor(connected ? GREEN : ORANGE, BG);
  tft.drawRightString(connected ? "Connected" : (setupApRunning ? "Setup AP" : "Offline"), 307, 139, 2);
  drawBrightnessControl();
  tft.setTextColor(CYAN, BG); tft.drawString("Edit settings in a browser:", 12, 204, 1);
  String address = connected ? "http://" + WiFi.localIP().toString() + "/settings"
                             : (setupApRunning ? "http://192.168.4.1/settings" : "Waiting for Wi-Fi");
  tft.setTextColor(WHITE, BG); tft.drawString(fitText(address, 300, 1), 12, 217, 1);
  tft.setTextColor(MUTED, BG); tft.drawString("Browser: admin / " + setupPassword, 12, 230, 1);
}

void showPage(DisplayPage page) {
  currentPage = page;
  tft.fillScreen(BG);
  if (page == PAGE_CLOCK) clockRenderValid = false;
  if (page == PAGE_STOPWATCH) stopwatchRenderValid = false;
  if (page == PAGE_CLOCK) {
    drawClock();
    drawWeather();
  } else if (page == PAGE_WEATHER) {
    drawFullWeather();
  } else if (page == PAGE_STOPWATCH) {
    tft.setTextColor(CYAN, BG); tft.drawCentreString("STOPWATCH", 160, 52, 2);
    drawStopwatchTime();
    drawStopwatchControls();
  } else {
    drawSettingsPage();
  }
  drawTabs();
}

// XPT2046 returns 12-bit samples; rotation 1 places raw Y along screen X.
bool readTouch(int &x, int &y) {
  if (digitalRead(TOUCH_IRQ) != LOW) return false;
  touchSpi.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE0));
  digitalWrite(TOUCH_CS, LOW);
  touchSpi.transfer(0xD0); uint16_t rawX = touchSpi.transfer16(0) >> 3;
  touchSpi.transfer(0x90); uint16_t rawY = touchSpi.transfer16(0) >> 3;
  digitalWrite(TOUCH_CS, HIGH);
  touchSpi.endTransaction();
  if (rawX < TOUCH_X_MIN || rawX > TOUCH_X_MAX || rawY < TOUCH_Y_MIN || rawY > TOUCH_Y_MAX) return false;
  // Touch panel's vertical axis is inverted relative to the display.
  x = constrain(map(rawY, TOUCH_Y_MIN, TOUCH_Y_MAX, 0, 319), 0, 319);
  y = constrain(map(rawX, TOUCH_X_MAX, TOUCH_X_MIN, 239, 0), 0, 239);
  return true;
}

void handleTouch(uint32_t now) {
  int x, y;
  bool down = readTouch(x, y);
  if (!down) { touchWasDown = false; return; }
  if (touchWasDown || now - lastTouchMs < TOUCH_DEBOUNCE_MS) return;
  touchWasDown = true; lastTouchMs = now;
  if (y < 48) {
    if (x < 80) showPage(PAGE_CLOCK);
    else if (x < 159) showPage(PAGE_WEATHER);
    else if (x < 238) showPage(PAGE_STOPWATCH);
    else showPage(PAGE_SETTINGS);
  } else if (currentPage == PAGE_SETTINGS && y >= 165 && y <= 195) {
    int level = map(constrain(x, 14, 306), 14, 306, 20, 255);
    setBrightness((uint8_t)level, true);
    drawBrightnessControl();
  } else if (currentPage == PAGE_STOPWATCH && y >= 160 && y < 225) {
    if (x < 160) {
      if (stopwatchRunning) stopwatchAccumulatedMs += now - stopwatchStartedMs;
      else stopwatchStartedMs = now;
      stopwatchRunning = !stopwatchRunning;
    } else {
      stopwatchRunning = false;
      stopwatchAccumulatedMs = 0;
    }
    drawStopwatchTime(); drawStopwatchControls();
  }
}

void drawScreen() {
  showPage(currentPage);
}

void logMqttMessage(char *topic, uint8_t *payload, unsigned int length) {
  char valueText[32];
  copyMqttPayload(payload, length, valueText, sizeof(valueText));
  float value;
  if (parseMqttFloat(valueText, value)) {
    if (strcmp(topic, MQTT_TEMP_TOPIC) == 0) {
      roomTemperature = value;
      Serial.printf("MQTT room temperature: %.1f C\n", roomTemperature);
    } else if (strcmp(topic, MQTT_HUMIDITY_TOPIC) == 0) {
      roomHumidity = value;
      Serial.printf("MQTT room humidity: %.0f%%\n", roomHumidity);
    } else {
      Serial.printf("MQTT unexpected topic %s: %s\n", topic, valueText);
    }
  } else {
    Serial.printf("MQTT invalid numeric payload on %s: %s\n", topic, valueText);
  }
}

void serviceMqtt(bool connected, uint32_t now) {
  if (!MQTT_BROKER[0] || !MQTT_TEMP_TOPIC[0] || !MQTT_HUMIDITY_TOPIC[0]) return;
  if (!connected) {
    if (mqtt.connected()) mqttTransport.stop();
    lastMqttAttemptMs = now - MQTT_RETRY_MS;
    return;
  }
  if (mqtt.connected()) {
    mqtt.loop();
    return;
  }
  if (now - lastMqttAttemptMs < MQTT_RETRY_MS) return;
  lastMqttAttemptMs = now;
  if (!mqtt.connect(mqttClientId)) {
    Serial.printf("MQTT connection failed (%d)\n", mqtt.state());
    return;
  }
  if (!mqtt.subscribe(MQTT_TEMP_TOPIC) || !mqtt.subscribe(MQTT_HUMIDITY_TOPIC)) {
    Serial.println("MQTT could not subscribe to both room sensor topics");
    mqtt.disconnect();
    return;
  }
  Serial.printf("MQTT subscriptions requested: %s and %s\n", MQTT_TEMP_TOPIC, MQTT_HUMIDITY_TOPIC);
}

void setup() {
  Serial.begin(115200); Serial.println("ClockWeatherCYD starting");
  ledcAttach(BACKLIGHT_PIN, BACKLIGHT_PWM_HZ, BACKLIGHT_PWM_BITS);
  ledcWrite(BACKLIGHT_PIN, displayBrightness);
  Serial.println("TFT backlight PWM initialized");
  tft.init(); tft.setRotation(1); tft.fillScreen(BG); tft.setTextDatum(TL_DATUM);
  pinMode(TOUCH_CS, OUTPUT); digitalWrite(TOUCH_CS, HIGH);
  pinMode(TOUCH_IRQ, INPUT);
  touchSpi.begin(TOUCH_SCLK, TOUCH_MISO, TOUCH_MOSI, TOUCH_CS);
  prefs.begin("clockwx", true);
  wifiSsid = prefs.getString("ssid", ""); wifiPassword = prefs.getString("pass", "");
  setupPassword = prefs.getString("webpass", "");
  displayBrightness = prefs.getUChar("bright", 180);
  city = prefs.getString("city", "Set location"); latitude = prefs.getFloat("lat", 0.0f); longitude = prefs.getFloat("lon", 0.0f); tzOffset = prefs.getString("tz", "0");
  prefs.end();
  displayBrightness = constrain(displayBrightness, 20, 255);
  ledcWrite(BACKLIGHT_PIN, displayBrightness);
  if (setupPassword.isEmpty()) {
    static const char alphabet[] = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
    for (int i = 0; i < 16; ++i) setupPassword += alphabet[esp_random() % (sizeof(alphabet) - 1)];
    prefs.begin("clockwx", false);
    prefs.putString("webpass", setupPassword);
    prefs.end();
  }
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  mqttTransport.setConnectionTimeout(1000);
  mqtt.setServer(MQTT_BROKER, 1883);
  mqtt.setSocketTimeout(1);
  mqtt.setCallback(logMqttMessage);
  snprintf(mqttClientId, sizeof(mqttClientId), "cyd-%012llx", (unsigned long long)ESP.getEfuseMac());
  lastMqttAttemptMs = millis() - MQTT_RETRY_MS;
  server.on("/", HTTP_GET, handleSettings); server.on("/settings", HTTP_GET, handleSettings); server.on("/save", HTTP_POST, handleSave);
  server.onNotFound(handleSettings); server.begin();
  if (!wifiSsid.isEmpty()) {
    WiFi.begin(wifiSsid.c_str(), wifiPassword.c_str());
    Serial.println("Connecting to saved Wi-Fi");
  }
  lastHomeConnectionMs = millis();
  lastApAttemptMs = lastHomeConnectionMs - 5000UL;
  weatherStatus = wifiSsid.isEmpty() ? "Configure Wi-Fi" : "Connecting Wi-Fi";
  drawScreen();
}

void loop() {
  server.handleClient();
  uint32_t now = millis();
  bool connected = WiFi.status() == WL_CONNECTED;
  bool apWasRunning = setupApRunning;
  if (connected) {
    lastHomeConnectionMs = now;
    if (setupApRunning && WiFi.mode(WIFI_STA)) setupApRunning = false;
  } else if (!setupApRunning &&
             (wifiSsid.isEmpty() || now - lastHomeConnectionMs >= SETUP_AP_DELAY_MS) &&
             now - lastApAttemptMs >= 5000UL) {
    lastApAttemptMs = now;
    setupApRunning = WiFi.softAP(AP_NAME, setupPassword.c_str(), 1, false);
    if (setupApRunning) Serial.printf("Setup AP ready: %s\n", AP_NAME);
    else Serial.println("ERROR: setup AP failed to start");
  }
  if (apWasRunning != setupApRunning && currentPage == PAGE_SETTINGS) showPage(PAGE_SETTINGS);
  handleTouch(now);
  serviceMqtt(connected, now);
  if (connected && (lastWeatherMs == 0 || now - lastWeatherMs >= WEATHER_INTERVAL_MS)) {
    lastWeatherMs = now; fetchWeather(); fetchAirQuality();
    if (currentPage == PAGE_CLOCK) drawWeather();
    else if (currentPage == PAGE_WEATHER) showPage(PAGE_WEATHER);
  }
  if (connected && !timeConfigured && lastWeatherMs != 0) {
    configTime((long)(tzOffset.toFloat() * 3600.0f), 0, "pool.ntp.org", "time.google.com");
    timeConfigured = true;
    Serial.println("NTP configured after initial weather requests");
  }
  if (now - lastDrawMs >= 1000) {
    lastDrawMs = now;
    if (currentPage == PAGE_CLOCK) drawClock();
    static bool wasConnected = false;
    if (connected != wasConnected || now % 60000UL < 1000UL) {
      bool connectionChanged = connected != wasConnected;
      wasConnected = connected;
      if (currentPage == PAGE_CLOCK) {
        if (connectionChanged) showPage(PAGE_CLOCK);
        else drawWeather();
      }
      else if (currentPage == PAGE_WEATHER) showPage(PAGE_WEATHER);
      else if (currentPage == PAGE_SETTINGS) showPage(PAGE_SETTINGS);
    }
  }
  if (currentPage == PAGE_STOPWATCH && stopwatchRunning && now - lastStopwatchDrawMs >= 50) {
    lastStopwatchDrawMs = now; drawStopwatchTime();
  }
  (void)timeConfigured;
  delay(5);
}
