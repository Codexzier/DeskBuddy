#pragma once
#include <Arduino.h>

// Display-Oberfläche (Layout A): Statusleiste oben, Augen/Bilder in der Mitte, Musikleiste unten.
// Läuft als eigene Task auf Kern 1.
namespace ui {
void initDisplay();                           // Display und Touch (I2C-Bus 0) vorbereiten
void start();                                 // Display-Task starten (nach allen Modulen)
void requestFactoryResetConfirm();            // BOOT-Taste 10 s gehalten
void showMessage(const String& title, const String& line, uint32_t ms);
}
