#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Nachrichten: neueste Folge eines Podcast-Feeds laden und über den Player abspielen
// (Sprachbefehl „newsletter“, Webseite). Text-zu-Sprache gibt es nicht.
namespace news {
enum class State : uint8_t { Bereit, Laedt, Spielt, Fehler };

void begin();
void request();          // Feed laden, neueste Folge abspielen
void stop();             // Wiedergabe der Nachrichten beenden
bool active();           // lädt oder spielt
State state();
String title();
void toJson(JsonObject out);

// vom Player gemeldet
void onStarted();
void onEnded(bool failed);
}
