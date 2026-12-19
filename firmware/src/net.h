#pragma once
#include <Arduino.h>

// WLAN: Einrichtung per Access Point + Captive Portal, normaler Betrieb im Heim-WLAN, Rückfall nach 2 min.
namespace net {
enum class Mode {
  Setup,      // keine WLAN-Daten: Access Point, Einrichtung WLAN + PIN
  Connecting, // Heim-WLAN wird verbunden
  Online,     // im Heim-WLAN
  Fallback    // Heim-WLAN nicht erreichbar: Access Point zusätzlich an, PIN bleibt gültig
};

void begin(bool forceSetup);
void loop();                      // aus loop() aufrufen (DNS, Zustandswechsel)
Mode mode();
bool apActive();
String apSsid();
String apPass();
String staIp();
int rssi();
bool timeValid();

// Einrichtung: Verbindung testen (asynchron), Zustand abfragen
void startTest(const String& ssid, const String& pass);
enum class TestState { Idle, Running, Ok, Failed };
TestState testState(String& ipOrReason);
String testedSsid();
String testedPass();

// WLAN-Scan (asynchron). Liefert true, wenn ein Ergebnis da ist; json = Array.
bool scanResult(String& json);
void startScan();
}
