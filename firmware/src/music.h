#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// MP3-Player: Titel aus /musik auf der microSD (ohne Karte: LittleFS), Ausgabe über ES8311 und Verstärker.
namespace music {
void begin();
void prev();
void togglePlay();
void next();
void play(int index);
void stop();
void rescan();
bool playing();
String title();
void toJson(JsonObject out);
const char* dir();   // "/musik"
}
