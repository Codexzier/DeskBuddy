#include "weather.h"
#include "settings.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {
SemaphoreHandle_t mtx;
weather::Data data;
volatile bool refresh = true;
const uint32_t INTERVAL_MS = 15UL * 60UL * 1000UL;

bool fetch(const Settings& s, weather::Data& out) {
  // Öffentliche Wetterdaten ohne Schlüssel: HTTP spart Speicher und Rechenzeit gegenüber TLS.
  String url = "http://api.open-meteo.com/v1/forecast?latitude=" + String(s.wetterLat, 4) +
               "&longitude=" + String(s.wetterLon, 4) +
               "&current=temperature_2m,relative_humidity_2m,weather_code,is_day,wind_speed_10m"
               "&daily=weather_code,temperature_2m_max,temperature_2m_min"
               "&timezone=Europe%2FBerlin&forecast_days=3";
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin(url)) { out.error = "Verbindung fehlgeschlagen"; return false; }
  int code = http.GET();
  if (code != 200) {
    out.error = "HTTP " + String(code);
    http.end();
    return false;
  }
  JsonDocument doc;
  DeserializationError e = deserializeJson(doc, http.getStream());
  http.end();
  if (e) { out.error = String("JSON: ") + e.c_str(); return false; }

  JsonObject c = doc["current"];
  out.temp = c["temperature_2m"] | NAN;
  out.code = c["weather_code"] | -1;
  out.isDay = (c["is_day"] | 1) == 1;
  out.humidity = c["relative_humidity_2m"] | -1;
  out.wind = c["wind_speed_10m"] | NAN;
  JsonObject d = doc["daily"];
  for (int i = 0; i < 3; i++) {
    out.days[i].tMax = d["temperature_2m_max"][i] | NAN;
    out.days[i].tMin = d["temperature_2m_min"][i] | NAN;
    out.days[i].code = d["weather_code"][i] | -1;
  }
  out.valid = !isnan(out.temp);
  out.error = out.valid ? "" : "Keine Daten";
  return out.valid;
}

void task(void*) {
  uint32_t last = 0;
  float lastLat = NAN, lastLon = NAN;
  for (;;) {
    Settings s = settings::get();
    if (s.wetterLat != lastLat || s.wetterLon != lastLon) refresh = true;
    bool due = refresh || !last || millis() - last > INTERVAL_MS;
    // bei Fehlern nach 1 min erneut versuchen
    if (!refresh && last && !data.valid && millis() - last > 60000) due = true;
    if (due && WiFi.status() == WL_CONNECTED) {
      refresh = false;
      lastLat = s.wetterLat;
      lastLon = s.wetterLon;
      weather::Data d;
      bool ok = fetch(s, d);
      d.atMs = millis();
      xSemaphoreTake(mtx, portMAX_DELAY);
      if (ok) data = d;
      else { data.error = d.error; if (millis() - data.atMs > 3 * INTERVAL_MS) data.valid = false; }
      xSemaphoreGive(mtx);
      if (!ok) log_w("Wetter: %s", d.error.c_str());
      last = millis();
    }
    vTaskDelay(pdMS_TO_TICKS(2000));
  }
}
}  // namespace

namespace weather {

void begin() {
  mtx = xSemaphoreCreateMutex();
  xTaskCreatePinnedToCore(task, "wetter", 6144, nullptr, 1, nullptr, 0);
}

Data get() {
  xSemaphoreTake(mtx, portMAX_DELAY);
  Data d = data;
  xSemaphoreGive(mtx);
  return d;
}

void refreshSoon() { refresh = true; }

const char* describe(int c) {
  switch (c) {
    case 0: return "klar";
    case 1: return "überwiegend klar";
    case 2: return "teilweise bewölkt";
    case 3: return "bedeckt";
    case 45: case 48: return "Nebel";
    case 51: case 53: case 55: return "Nieselregen";
    case 56: case 57: return "gefrierender Niesel";
    case 61: return "leichter Regen";
    case 63: return "Regen";
    case 65: return "starker Regen";
    case 66: case 67: return "gefrierender Regen";
    case 71: return "leichter Schneefall";
    case 73: return "Schneefall";
    case 75: return "starker Schneefall";
    case 77: return "Schneegriesel";
    case 80: case 81: case 82: return "Regenschauer";
    case 85: case 86: return "Schneeschauer";
    case 95: return "Gewitter";
    case 96: case 99: return "Gewitter mit Hagel";
    default: return "unbekannt";
  }
}

Icon iconFor(int c) {
  if (c < 0) return Icon::None;
  if (c <= 1) return Icon::Sun;
  if (c == 2) return Icon::PartCloud;
  if (c == 3) return Icon::Cloud;
  if (c == 45 || c == 48) return Icon::Fog;
  if ((c >= 71 && c <= 77) || c == 85 || c == 86) return Icon::Snow;
  if (c >= 95) return Icon::Thunder;
  return Icon::Rain;
}

static void putNum(JsonObject o, const char* key, float v, int digits) {
  if (isnan(v)) o[key] = nullptr;
  else o[key] = serialized(String(v, digits));
}

void toJson(JsonObject out) {
  Data d = get();
  Settings s = settings::get();
  out["ort"] = s.wetterOrt;
  out["gueltig"] = d.valid;
  if (d.error.length()) out["fehler"] = d.error;
  if (!d.valid) return;
  putNum(out, "temperatur", d.temp, 1);
  out["code"] = d.code;
  out["text"] = describe(d.code);
  out["tag"] = d.isDay;
  out["feuchte"] = d.humidity;
  putNum(out, "wind", d.wind, 0);
  out["alter_s"] = (millis() - d.atMs) / 1000;
  JsonArray days = out["tage"].to<JsonArray>();
  for (auto& t : d.days) {
    JsonObject o = days.add<JsonObject>();
    putNum(o, "max", t.tMax, 0);
    putNum(o, "min", t.tMin, 0);
    o["code"] = t.code;
    o["text"] = describe(t.code);
  }
}

}  // namespace weather
