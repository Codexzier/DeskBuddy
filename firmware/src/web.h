#pragma once
#include <Arduino.h>

// Webserver: Webseite aus LittleFS, Einrichtung (WLAN + PIN), PIN-Anmeldung, REST-Schnittstelle.
namespace web {
void begin();
void loop();   // verzögerter Neustart
}
