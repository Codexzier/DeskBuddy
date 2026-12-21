#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Wetter von Open-Meteo (ohne API-Schlüssel), alle 15 Minuten und nach Ortswechsel.
namespace weather {
struct Day {
  float tMax = NAN, tMin = NAN;
  int code = -1;
};
struct Data {
  bool valid = false;
  float temp = NAN;
  int code = -1;        // WMO-Wettercode
  bool isDay = true;
  int humidity = -1;
  float wind = NAN;     // km/h
  Day days[3];
  uint32_t atMs = 0;
  String error;
};

void begin();
Data get();
void refreshSoon();
void toJson(JsonObject out);
const char* describe(int code);   // deutsche Beschreibung (für die Webseite)

// Symbolgruppe für die Statusleiste
enum class Icon { None, Sun, PartCloud, Cloud, Fog, Rain, Snow, Thunder };
Icon iconFor(int code);
}
