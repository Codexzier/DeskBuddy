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
void playStream(const String& url, const String& title);   // Nachrichten-Folge (HTTP/HTTPS)
void playSound(const char* path);                          // kurzer Ton aus LittleFS (WAV/MP3)
bool playing();
String title();                       // Titel oder Name der Nachrichten-Folge
void toJson(JsonObject out);
const char* dir();   // "/musik"
}
