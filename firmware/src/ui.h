#pragma once
#include <Arduino.h>

// Display-Oberfläche (Layout A): Statusleiste oben, Augen/Bilder in der Mitte, Musikleiste unten.
// Läuft als eigene Task auf Kern 1.
namespace ui {
void begin();
void setWeather(const String& text);          // z. B. "4°C" (Wetter-Modul folgt)
void requestFactoryResetConfirm();            // BOOT-Taste 10 s gehalten
void showMessage(const String& title, const String& line, uint32_t ms);
}
