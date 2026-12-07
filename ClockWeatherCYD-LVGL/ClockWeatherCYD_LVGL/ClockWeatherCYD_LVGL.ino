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
#include <lvgl.h>
LV_FONT_DECLARE(cyd_digits_64);
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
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

void setBrightness(uint8_t level, bool save) {
  displayBrightness = level;
  ledcWrite(BACKLIGHT_PIN, displayBrightness);
  if (save) {
    Preferences brightnessPrefs; brightnessPrefs.begin("clockwx", false); brightnessPrefs.putUChar("bright", displayBrightness); brightnessPrefs.end();
  }
}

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


// Only loop()/LVGL callbacks access widgets. Worker owns all network objects and
// mutable String/weather globals. A length-one POD queue is the only UI bridge.
struct Snapshot { char readings[5][20], hourly[3][80], hourTemps[3][16], place[80], currentTemp[24], conditionText[60], details[6][24], daily[3][100], dayTemps[3][60], settings[420]; float pm25; int aqi, currentIcon, hourIcons[3], dayIcons[3]; };
QueueHandle_t snapshots;
lv_obj_t *clockLabel, *secondsLabel, *dateLabel, *readingLabels[5], *hourLabels[3], *hourTempLabels[3], *placeLabel, *currentTempLabel, *conditionLabel, *detailLabels[6], *dayLabels[3], *dayTempLabels[3], *settingsLabel, *timerLabel, *startLabel;
lv_obj_t *forecastTitle;
lv_obj_t *weatherIcons[7];
int weatherIconCodes[7]={-1,-1,-1,-1,-1,-1,-1};
static uint16_t pixels[320 * 12]; // 7,680 bytes, no full framebuffer or PSRAM
void flushDisplay(lv_display_t *display, const lv_area_t *a, uint8_t *data) {
 const uint32_t count=(a->x2-a->x1+1)*(a->y2-a->y1+1);
 lv_draw_sw_rgb565_swap(data,count);
 tft.startWrite(); tft.setAddrWindow(a->x1,a->y1,a->x2-a->x1+1,a->y2-a->y1+1);
 tft.pushColors(reinterpret_cast<uint16_t *>(data),count,false); tft.endWrite();
 lv_display_flush_ready(display);
}
void touchRead(lv_indev_t *, lv_indev_data_t *d) {
 int x,y; bool down=readTouch(x,y); d->state=down?LV_INDEV_STATE_PRESSED:LV_INDEV_STATE_RELEASED;
 if(down) { d->point.x=x; d->point.y=y; }
}
static uint32_t tickMillis() { return millis(); }
static constexpr uint32_t UI_BG=0x020303, UI_CARD=0x101313, UI_TEXT=0xf2f5f4, UI_MUTED=0xa5b0ae, UI_ACCENT=0x70dfc3;
lv_font_t *fixedDigits20;
// Reuse the existing glyph bitmaps, but give every digit a fixed-width cell.
bool fixedDigitMetrics(const lv_font_t *font,lv_font_glyph_dsc_t *glyph,uint32_t letter,uint32_t) {
 const lv_font_t *base=&lv_font_montserrat_20;
 if(!base->get_glyph_dsc(base,glyph,letter,0)) return false;
 if((letter>='0' && letter<='9') || letter=='-') {
  int width=14;
  glyph->adv_w=width; glyph->ofs_x=(width-glyph->box_w)/2;
 }
 return true;
}
void setTextIfChanged(lv_obj_t *o,const char *text) {
 if(strcmp(lv_label_get_text(o),text)!=0) lv_label_set_text(o,text);
}
void logMemoryUsage() {
 lv_mem_monitor_t gui; lv_mem_monitor(&gui);
 uint32_t total=ESP.getHeapSize(), free=ESP.getFreeHeap();
 Serial.printf("MEM heap total=%lu used=%lu free=%lu min_free=%lu largest=%lu bytes\n",
  (unsigned long)total,(unsigned long)(total-free),(unsigned long)free,
  (unsigned long)ESP.getMinFreeHeap(),(unsigned long)ESP.getMaxAllocHeap());
 Serial.printf("MEM LVGL total=%lu used=%lu free=%lu largest=%lu used_pct=%u frag_pct=%u\n",
  (unsigned long)gui.total_size,(unsigned long)(gui.total_size-gui.free_size),
  (unsigned long)gui.free_size,(unsigned long)gui.free_biggest_size,gui.used_pct,gui.frag_pct);
}
// Three-color summary of EPA Good / Moderate / higher categories.
// PM2.5 colors use concentration, not the separate overall US AQI reading.
uint32_t airQualityColor(float value,float goodMax,float moderateMax) {
 if(isnan(value) || value<0) return UI_MUTED;
 return value<=goodMax?0x75e09a:(value<=moderateMax?0xffcd66:0xff7878);
}
lv_obj_t *label(lv_obj_t *parent,int x,int y,int w,const char *text) {
 auto *o=lv_label_create(parent); lv_obj_set_pos(o,x,y); lv_obj_set_width(o,w); lv_label_set_text(o,text);
 lv_obj_set_style_text_color(o,lv_color_hex(UI_TEXT),0); return o;
}
// Small native widgets keep the interface sharp without bitmap assets or PSRAM.
void textStyle(lv_obj_t *o,uint32_t color,bool centered=false) {
 lv_obj_set_style_text_color(o,lv_color_hex(color),0);
 if(centered) lv_obj_set_style_text_align(o,LV_TEXT_ALIGN_CENTER,0);
}
lv_obj_t *card(lv_obj_t *parent,int x,int y,int w,int h) {
 auto *o=lv_obj_create(parent); lv_obj_set_pos(o,x,y); lv_obj_set_size(o,w,h);
 lv_obj_set_style_bg_color(o,lv_color_hex(UI_CARD),0); lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
 lv_obj_set_style_text_color(o,lv_color_hex(UI_TEXT),0);
 lv_obj_set_style_border_width(o,0,0); lv_obj_set_style_radius(o,8,0); lv_obj_set_style_pad_all(o,6,0);
 lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE); lv_obj_add_flag(o,LV_OBJ_FLAG_SCROLL_CHAIN_HOR); return o;
}
// Weather glyphs drawn by LVGL: no external font, image files or framebuffer.
void weatherIconDraw(lv_event_t *e) {
 auto *o=lv_event_get_target_obj(e); lv_area_t a; lv_obj_get_coords(o,&a);
 auto *layer=lv_event_get_layer(e); int code=*(int *)lv_event_get_user_data(e);
 auto line=[&](int x1,int y1,int x2,int y2,uint32_t color) {
  lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d); d.color=lv_color_hex(color); d.width=2;
  d.round_start=d.round_end=1; d.p1.x=a.x1+x1; d.p1.y=a.y1+y1; d.p2.x=a.x1+x2; d.p2.y=a.y1+y2; lv_draw_line(layer,&d);
 };
 auto blob=[&](int x,int y,int w,int h,uint32_t color) {
  lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d); d.bg_color=lv_color_hex(color); d.bg_opa=LV_OPA_COVER; d.radius=LV_RADIUS_CIRCLE;
  lv_area_t r={a.x1+x,a.y1+y,a.x1+x+w-1,a.y1+y+h-1}; lv_draw_rect(layer,&d,&r);
 };
 if(code<0) { line(10,16,22,16,UI_MUTED); return; }
 if(code<=2) {
  blob(8,5,14,14,0xffcf5c);
  line(15,0,15,2,0xffcf5c); line(15,22,15,24,0xffcf5c); line(3,12,5,12,0xffcf5c); line(25,12,27,12,0xffcf5c);
  line(5,2,7,4,0xffcf5c); line(23,20,25,22,0xffcf5c); line(23,4,25,2,0xffcf5c); line(5,22,7,20,0xffcf5c);
  if(code==0) return;
 }
 blob(3,12,16,12,0xb8cce4); blob(11,7,15,17,0xb8cce4); blob(19,13,12,11,0xb8cce4);
 if(code==45 || code==48) { line(3,27,27,27,UI_MUTED); line(8,31,23,31,UI_MUTED); }
 else if(code>=95) { line(18,22,13,27,0xffcf5c); line(13,27,20,27,0xffcf5c); line(20,27,16,31,0xffcf5c); }
 else if(code>=71 && code<=77 || code==85 || code==86) {
  line(10,25,10,31,UI_TEXT); line(7,28,13,28,UI_TEXT); line(23,25,23,31,UI_TEXT); line(20,28,26,28,UI_TEXT);
 }
 else if(code>=51) { for(int x=8;x<30;x+=8) line(x,25,x-2,30,0x63baff); }
}
void weatherIcon(lv_obj_t *parent,int x,int y,int index) {
 auto *o=lv_obj_create(parent); lv_obj_remove_style_all(o); lv_obj_set_pos(o,x,y); lv_obj_set_size(o,32,32);
 lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE); lv_obj_remove_flag(o,LV_OBJ_FLAG_CLICKABLE); lv_obj_add_flag(o,LV_OBJ_FLAG_GESTURE_BUBBLE);
 lv_obj_add_event_cb(o,weatherIconDraw,LV_EVENT_DRAW_MAIN,&weatherIconCodes[index]); weatherIcons[index]=o;
}
String val(float v,int digits=1) { return isnan(v)?String("--"):String(v,digits); }
void publishSnapshot() {
 Snapshot p={};
 val(roomTemperature).toCharArray(p.readings[0],sizeof p.readings[0]);
 (val(roomHumidity,0)+"%").toCharArray(p.readings[1],sizeof p.readings[1]);
 val(temperature).toCharArray(p.readings[2],sizeof p.readings[2]);
 (val(humidity,0)+"%").toCharArray(p.readings[3],sizeof p.readings[3]);
 (currentAqi<0?String("--"):String(currentAqi)).toCharArray(p.readings[4],sizeof p.readings[4]); p.aqi=currentAqi; p.pm25=pm25;
 p.currentIcon=currentCode;
 for(int i=0;i<3;i++) {
  p.hourIcons[i]=nextHourCode[i]; nextHourLabel[i].toCharArray(p.hourly[i],sizeof p.hourly[i]);
  (val(nextHourTemp[i],0)+"°").toCharArray(p.hourTemps[i],sizeof p.hourTemps[i]);
 }
 city.toCharArray(p.place,sizeof p.place);
 (val(temperature)+"\xC2\xB0" "C").toCharArray(p.currentTemp,sizeof p.currentTemp);
 (currentCode<0?weatherStatus:condition(currentCode)).toCharArray(p.conditionText,sizeof p.conditionText);
 String details[]={val(feelsLike)+"\xC2\xB0" "C",val(humidity,0)+"%",val(windSpeed,0)+" km/h",val(currentRain)+" mm",currentAqi<0?String("--"):String(currentAqi),val(pm25)+" ug/m3"};
 for(int i=0;i<6;i++) details[i].toCharArray(p.details[i],sizeof p.details[i]);
 // API daily index zero is today; show tomorrow and the following two days.
 for(int i=0;i<3;i++) {
  int day=i+1; p.dayIcons[i]=dayCode[day]; dayLabel[day].toCharArray(p.daily[i],sizeof p.daily[i]);
  ("H "+val(dayHigh[day],0)+"\xC2\xB0" "C\nL "+val(dayLow[day],0)+"\xC2\xB0" "C").toCharArray(p.dayTemps[i],sizeof p.dayTemps[i]);
 }
 bool connected=WiFi.status()==WL_CONNECTED;
 String st=city.substring(0,20)+" | UTC "+tzOffset+"\nWi-Fi: "+(connected?String("Connected"):(setupApRunning?String("Setup AP"):String("Offline")))+"\n"+(connected?"http://"+WiFi.localIP().toString():String("http://192.168.4.1"))+"\n/settings   User: admin\nAP: "+AP_NAME+"\nPassword: "+setupPassword;
 st.toCharArray(p.settings,sizeof p.settings); xQueueOverwrite(snapshots,&p);
}
void timerEvent(lv_event_t *e) {
 uint32_t now=millis();
 if(lv_event_get_user_data(e)) { stopwatchRunning=false; stopwatchAccumulatedMs=0; }
 else { if(stopwatchRunning) stopwatchAccumulatedMs+=now-stopwatchStartedMs; else stopwatchStartedMs=now; stopwatchRunning=!stopwatchRunning; }
 lv_label_set_text(startLabel,stopwatchRunning?LV_SYMBOL_PAUSE "  PAUSE":LV_SYMBOL_PLAY "  START");
}
void brightnessEvent(lv_event_t *e) {
 auto *slider=(lv_obj_t *)lv_event_get_target(e);
 setBrightness((uint8_t)lv_slider_get_value(slider),lv_event_get_code(e)==LV_EVENT_RELEASED);
}
void initGui() {
 snapshots=xQueueCreate(1,sizeof(Snapshot)); configASSERT(snapshots);
 lv_init(); lv_tick_set_cb(tickMillis);
 fixedDigits20=(lv_font_t *)lv_malloc(sizeof(lv_font_t)); configASSERT(fixedDigits20);
 *fixedDigits20=lv_font_montserrat_20; fixedDigits20->get_glyph_dsc=fixedDigitMetrics; fixedDigits20->kerning=LV_FONT_KERNING_NONE;
 auto *d=lv_display_create(320,240); lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB565);
 lv_display_set_buffers(d,pixels,nullptr,sizeof pixels,LV_DISPLAY_RENDER_MODE_PARTIAL); lv_display_set_flush_cb(d,flushDisplay);
 auto *input=lv_indev_create(); lv_indev_set_type(input,LV_INDEV_TYPE_POINTER); lv_indev_set_read_cb(input,touchRead);
 lv_obj_set_style_bg_color(lv_screen_active(),lv_color_hex(UI_BG),0);
 lv_obj_set_style_text_color(lv_screen_active(),lv_color_hex(UI_TEXT),0);
 auto *tabs=lv_tabview_create(lv_screen_active()); lv_obj_set_size(tabs,320,240); lv_tabview_set_tab_bar_size(tabs,28);
 lv_obj_set_style_bg_color(tabs,lv_color_hex(UI_BG),0);
 auto *content=lv_tabview_get_content(tabs);
 lv_obj_set_scroll_dir(content,LV_DIR_HOR); lv_obj_set_scroll_snap_x(content,LV_SCROLL_SNAP_CENTER);
 auto *bar=lv_tabview_get_tab_bar(tabs);
 lv_obj_set_style_bg_color(bar,lv_color_hex(UI_CARD),0); lv_obj_set_style_bg_opa(bar,LV_OPA_COVER,0);
 const char *names[]={"Clock","Weather","Timer","Settings"}; lv_obj_t *pages[4];
 for(int i=0;i<4;i++) {
  pages[i]=lv_tabview_add_tab(tabs,names[i]); lv_obj_set_style_pad_all(pages[i],6,0);
  auto *tabButton=lv_tabview_get_tab_button(tabs,i);
  lv_obj_set_style_text_color(lv_obj_get_child(tabButton,0),lv_color_hex(UI_TEXT),0);
  lv_obj_set_style_text_color(tabButton,lv_color_hex(UI_MUTED),0);
  lv_obj_set_style_pad_all(tabButton,0,0);
  lv_obj_set_style_shadow_width(tabButton,0,0);
  lv_obj_set_style_text_color(tabButton,lv_color_hex(UI_ACCENT),LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(tabButton,lv_color_hex(0x1b2925),LV_STATE_CHECKED);
  lv_obj_set_style_border_color(tabButton,lv_color_hex(UI_ACCENT),LV_STATE_CHECKED);
  lv_obj_set_style_border_side(tabButton,LV_BORDER_SIDE_BOTTOM,LV_STATE_CHECKED);
  lv_obj_set_style_border_width(tabButton,3,LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(pages[i],lv_color_hex(UI_BG),0);
  lv_obj_set_style_text_color(pages[i],lv_color_hex(UI_TEXT),0);
  lv_obj_add_flag(pages[i],LV_OBJ_FLAG_SCROLL_CHAIN_HOR);
  lv_obj_set_scroll_dir(pages[i],LV_DIR_VER); lv_obj_set_scrollbar_mode(pages[i],LV_SCROLLBAR_MODE_AUTO);
  lv_obj_set_style_bg_color(pages[i],lv_color_hex(UI_ACCENT),LV_PART_SCROLLBAR);
 }
 auto *hero=card(pages[0],0,0,202,128);
 auto *caption=label(hero,0,4,190,"LOCAL TIME"); textStyle(caption,UI_MUTED,true); lv_obj_set_style_text_font(caption,&lv_font_montserrat_12,0);
 auto *clockRow=lv_obj_create(hero); lv_obj_remove_style_all(clockRow); lv_obj_set_pos(clockRow,0,23); lv_obj_set_size(clockRow,190,72);
 lv_obj_remove_flag(clockRow,LV_OBJ_FLAG_SCROLLABLE);
 clockLabel=label(clockRow,8,0,138,"--:--"); lv_obj_set_size(clockLabel,138,70); lv_obj_set_style_text_font(clockLabel,&cyd_digits_64,0); lv_label_set_long_mode(clockLabel,LV_LABEL_LONG_CLIP);
 secondsLabel=label(clockRow,146,49,35,":--"); lv_obj_set_size(secondsLabel,35,22); lv_obj_set_style_text_font(secondsLabel,fixedDigits20,0); textStyle(secondsLabel,UI_ACCENT); lv_label_set_long_mode(secondsLabel,LV_LABEL_LONG_CLIP);
 dateLabel=label(hero,0,97,190,"Syncing time..."); textStyle(dateLabel,UI_MUTED,true); lv_obj_set_style_text_font(dateLabel,&lv_font_montserrat_12,0);
 auto *sensors=card(pages[0],206,0,102,128);
 lv_obj_set_style_pad_left(sensors,4,0); lv_obj_set_style_pad_right(sensors,4,0);
 const char *readingNames[]={"T","RH","out T","out RH","AQI"};
 for(int i=0;i<5;i++) {
  bool isTemperature=i==0 || i==2;
  auto *name=label(sensors,0,i*24+4,isTemperature?32:44,readingNames[i]); textStyle(name,UI_MUTED); lv_obj_set_style_text_font(name,&lv_font_montserrat_12,0); lv_label_set_long_mode(name,LV_LABEL_LONG_CLIP);
  readingLabels[i]=label(sensors,isTemperature?32:44,i*24+(isTemperature?0:4),isTemperature?46:50,"--");
  lv_obj_set_style_text_font(readingLabels[i],isTemperature?&lv_font_montserrat_20:&lv_font_montserrat_14,0);
  if(isTemperature) {
   auto *unit=label(sensors,78,i*24+5,16,"\xC2\xB0" "C");
   lv_obj_set_style_text_font(unit,&lv_font_montserrat_12,0); textStyle(unit,UI_MUTED);
  }
  lv_obj_set_height(readingLabels[i],22); lv_label_set_long_mode(readingLabels[i],LV_LABEL_LONG_CLIP);
  lv_obj_set_style_text_align(readingLabels[i],LV_TEXT_ALIGN_RIGHT,0);
 }
 auto *hourTitle=label(pages[0],4,133,300,"NEXT HOURS"); textStyle(hourTitle,UI_ACCENT); lv_obj_set_style_text_font(hourTitle,&lv_font_montserrat_12,0);
 for(int i=0;i<3;i++) {
  auto *c=card(pages[0],i*104,147,100,53);
  hourLabels[i]=label(c,0,-2,88,"--:--"); textStyle(hourLabels[i],UI_MUTED,true); lv_obj_set_style_text_font(hourLabels[i],&lv_font_montserrat_12,0);
  weatherIcon(c,4,14,i);
  hourTempLabels[i]=label(c,40,18,48,"--°"); lv_obj_set_style_text_font(hourTempLabels[i],&lv_font_montserrat_20,0); textStyle(hourTempLabels[i],UI_TEXT,true);
 }
 auto *current=card(pages[1],0,0,202,90);
 placeLabel=label(current,0,-2,190,"Weather"); textStyle(placeLabel,UI_MUTED); lv_obj_set_style_text_font(placeLabel,&lv_font_montserrat_12,0); lv_label_set_long_mode(placeLabel,LV_LABEL_LONG_DOT);
 currentTempLabel=label(current,0,22,150,"--\xC2\xB0" "C"); lv_obj_set_style_text_font(currentTempLabel,&lv_font_montserrat_32,0);
 conditionLabel=label(current,0,64,190,"Waiting for weather"); lv_obj_set_style_text_font(conditionLabel,&lv_font_montserrat_12,0); textStyle(conditionLabel,UI_ACCENT); lv_label_set_long_mode(conditionLabel,LV_LABEL_LONG_DOT);
 weatherIcon(current,154,22,3);
 const char *detailNames[]={"FEELS LIKE","HUMIDITY","WIND","RAIN","US AQI","PM2.5"};
 auto *comfort=card(pages[1],206,0,102,90);
 for(int i=0;i<2;i++) {
  auto *name=label(comfort,0,i*44-2,90,detailNames[i]); textStyle(name,UI_MUTED); lv_obj_set_style_text_font(name,&lv_font_montserrat_12,0);
  detailLabels[i]=label(comfort,0,i*44+12,90,"--"); lv_obj_set_style_text_font(detailLabels[i],&lv_font_montserrat_20,0);
 }
 auto *detailCard=card(pages[1],0,94,308,40);
 lv_obj_set_style_pad_all(detailCard,4,0);
 for(int i=2;i<6;i++) {
  int x=(i-2)*75;
  auto *name=label(detailCard,x,-2,71,detailNames[i]); textStyle(name,UI_MUTED); lv_obj_set_style_text_font(name,&lv_font_montserrat_12,0);
  detailLabels[i]=label(detailCard,x,14,71,"--"); lv_obj_set_style_text_font(detailLabels[i],i==5?&lv_font_montserrat_12:&lv_font_montserrat_14,0);
 }
 forecastTitle=label(pages[1],4,136,300,"NEXT THREE DAYS"); textStyle(forecastTitle,UI_ACCENT); lv_obj_set_style_text_font(forecastTitle,&lv_font_montserrat_12,0);
 for(int i=0;i<3;i++) {
  auto *c=card(pages[1],i*104,152,100,48);
  dayLabels[i]=label(c,0,-4,88,"--"); textStyle(dayLabels[i],UI_MUTED,true); lv_obj_set_style_text_font(dayLabels[i],&lv_font_montserrat_12,0);
  weatherIcon(c,0,10,i+4);
  dayTempLabels[i]=label(c,34,10,54,"H --\nL --"); lv_obj_set_style_text_font(dayTempLabels[i],&lv_font_montserrat_12,0);
 }
 auto *timerTitle=label(pages[2],0,0,308,LV_SYMBOL_LOOP "  STOPWATCH"); textStyle(timerTitle,UI_ACCENT,true); lv_obj_set_style_text_font(timerTitle,&lv_font_montserrat_12,0);
 auto *timerCard=card(pages[2],0,22,308,114);
 timerLabel=label(timerCard,0,16,296,"00:00:00"); lv_obj_set_size(timerLabel,296,70); lv_obj_set_style_text_font(timerLabel,&cyd_digits_64,0); textStyle(timerLabel,UI_TEXT,true);
 lv_obj_set_style_text_letter_space(timerLabel,0,0);
 lv_label_set_long_mode(timerLabel,LV_LABEL_LONG_CLIP);
 for(int i=0;i<2;i++) {
  auto *b=lv_button_create(pages[2]); lv_obj_set_pos(b,i*156,148); lv_obj_set_size(b,152,48);
  lv_obj_set_style_radius(b,12,0); lv_obj_set_style_shadow_width(b,0,0);
  lv_obj_set_style_bg_color(b,lv_color_hex(i?UI_CARD:UI_ACCENT),0);
  lv_obj_set_style_bg_color(b,lv_color_hex(i?0x2d3532:0x3aa88b),LV_STATE_PRESSED);
  lv_obj_set_style_text_color(b,lv_color_hex(i?UI_TEXT:UI_BG),0);
  auto *l=lv_label_create(b); textStyle(l,i?UI_TEXT:UI_BG); lv_label_set_text(l,i?LV_SYMBOL_REFRESH "  RESET":LV_SYMBOL_PLAY "  START"); lv_obj_center(l);
  if(!i)startLabel=l; lv_obj_add_event_cb(b,timerEvent,LV_EVENT_CLICKED,(void *)(uintptr_t)i);
 }
 auto *displayCard=card(pages[3],0,0,308,56);
 textStyle(label(displayCard,0,0,284,LV_SYMBOL_IMAGE "  DISPLAY BRIGHTNESS"),UI_ACCENT);
 auto *slider=lv_slider_create(displayCard); lv_obj_set_pos(slider,12,32); lv_obj_set_size(slider,272,8);
 lv_obj_set_style_bg_color(slider,lv_color_hex(0x2d3532),LV_PART_MAIN);
 lv_obj_set_style_bg_color(slider,lv_color_hex(UI_ACCENT),LV_PART_INDICATOR);
 lv_obj_set_style_bg_color(slider,lv_color_hex(UI_TEXT),LV_PART_KNOB);
 lv_obj_set_style_pad_all(slider,8,LV_PART_KNOB);
 lv_slider_set_range(slider,20,255); lv_slider_set_value(slider,displayBrightness,LV_ANIM_OFF);
 lv_obj_add_event_cb(slider,brightnessEvent,LV_EVENT_VALUE_CHANGED,nullptr); lv_obj_add_event_cb(slider,brightnessEvent,LV_EVENT_RELEASED,nullptr);
 textStyle(label(pages[3],4,62,300,LV_SYMBOL_WIFI "  CONNECTION & SETUP"),UI_ACCENT);
 auto *setupCard=card(pages[3],0,82,308,114);
 settingsLabel=label(setupCard,0,0,296,"Loading settings"); lv_obj_set_style_text_line_space(settingsLabel,0,0);
}
void loop() {
 Snapshot p; if(xQueueReceive(snapshots,&p,0)==pdTRUE) {
 for(int i=0;i<5;i++) {
  if(i==0 || i==2) {
   lv_point_t size; lv_text_get_size(&size,p.readings[i],&lv_font_montserrat_20,0,0,LV_COORD_MAX,LV_TEXT_FLAG_NONE);
   // Keep the temperature font constant; extreme values omit the decimal.
   if(size.x>46) snprintf(p.readings[i],sizeof p.readings[i],"%.0f",atof(p.readings[i]));
  }
  lv_label_set_text(readingLabels[i],p.readings[i]);
 }
 lv_label_set_text(placeLabel,p.place); lv_label_set_text(currentTempLabel,p.currentTemp); lv_label_set_text(conditionLabel,p.conditionText);
 for(int i=0;i<6;i++)lv_label_set_text(detailLabels[i],p.details[i]);
 textStyle(detailLabels[4],airQualityColor(p.aqi,50,100));
 textStyle(detailLabels[5],airQualityColor(p.pm25,9.0f,35.4f));
 textStyle(readingLabels[4],airQualityColor(p.aqi,50,100));
 lv_label_set_text(settingsLabel,p.settings);
 for(int i=0;i<3;i++) { lv_label_set_text(hourLabels[i],p.hourly[i]); lv_label_set_text(hourTempLabels[i],p.hourTemps[i]); }
 for(int i=0;i<3;i++) { lv_label_set_text(dayLabels[i],p.daily[i]); lv_label_set_text(dayTempLabels[i],p.dayTemps[i]); }
 for(int i=0;i<7;i++) {
  int code=i<3?p.hourIcons[i]:(i==3?p.currentIcon:p.dayIcons[i-4]);
  if(weatherIconCodes[i]!=code) { weatherIconCodes[i]=code; lv_obj_invalidate(weatherIcons[i]); }
 }
 // Long setup credentials remain reachable without moving the fixed weather grid.
 lv_obj_update_layout(settingsLabel);
 lv_obj_set_height(lv_obj_get_parent(settingsLabel),lv_obj_get_height(settingsLabel)+12);
 }
 static uint32_t last=0; uint32_t now=millis(); if(now-last>=100) {
 last=now; struct tm tmNow; char text[80]="--:--";
 if(getLocalTime(&tmNow,0)) {
  strftime(text,sizeof text,"%a, %d %b %Y",&tmNow); setTextIfChanged(dateLabel,text);
  strftime(text,sizeof text,":%S",&tmNow); setTextIfChanged(secondsLabel,text);
  strftime(text,sizeof text,"%H:%M",&tmNow);
 }
 setTextIfChanged(clockLabel,text);
 uint32_t elapsed=stopwatchAccumulatedMs+(stopwatchRunning?now-stopwatchStartedMs:0);
 snprintf(text,sizeof text,"%02lu:%02lu:%02lu",(unsigned long)(elapsed/3600000),(unsigned long)(elapsed/60000%60),(unsigned long)(elapsed/1000%60));
 setTextIfChanged(timerLabel,text);
 }
 static uint32_t lastMemoryLog=0;
 if((lastMemoryLog==0 && now>=5000) || (lastMemoryLog!=0 && now-lastMemoryLog>=30000)) {
  lastMemoryLog=now; logMemoryUsage();
 }
 lv_timer_handler(); delay(5);
}
void setup() {
  Serial.begin(115200); Serial.println("ClockWeatherCYD starting");
  Serial.printf("MEM flash chip=%lu sketch=%lu ota_slot=%lu bytes\n",
   (unsigned long)ESP.getFlashChipSize(),(unsigned long)ESP.getSketchSize(),(unsigned long)ESP.getFreeSketchSpace());
  ledcAttach(BACKLIGHT_PIN, BACKLIGHT_PWM_HZ, BACKLIGHT_PWM_BITS);
  ledcWrite(BACKLIGHT_PIN, displayBrightness);
  Serial.println("TFT backlight PWM initialized");
  tft.init(); tft.setRotation(1); tft.fillScreen(BG);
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
  initGui();
  xTaskCreatePinnedToCore(networkTask, "network", 12288, nullptr, 1, nullptr, 0);
}

void networkTask(void *) {
 for (;;) {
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


  serviceMqtt(connected, now);
  if (connected && (lastWeatherMs == 0 || now - lastWeatherMs >= WEATHER_INTERVAL_MS)) {
    lastWeatherMs = now; fetchWeather(); fetchAirQuality();

  }
  if (connected && !timeConfigured && lastWeatherMs != 0) {
    configTime((long)(tzOffset.toFloat() * 3600.0f), 0, "pool.ntp.org", "time.google.com");
    timeConfigured = true;
    Serial.println("NTP configured after initial weather requests");
  }
  publishSnapshot();
  vTaskDelay(pdMS_TO_TICKS(50));
 }
}
