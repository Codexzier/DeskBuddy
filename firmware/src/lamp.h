#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Lampe über den home-lightcontroller (Raspberry Pi, HTTP-API auf Port 8088).
// Befehle laufen in einer eigenen Task, damit Webserver und Display nicht blockieren.
namespace lamp {
void begin();
bool configured();
void on();                      // Farbe aus den Einstellungen auf alle/den gewählten Empfänger
void off();
void toggle();
void setColor(uint32_t rgb);    // einschalten mit Farbe
void startScene(const String& id);
void refreshSoon();
void toJson(JsonObject out);    // Status, Szenen, letzter Fehler
}
