#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "config.h"

// Alle Einstellungen, die über die Webseite geändert werden und im NVS bleiben.
enum class Orientation : uint8_t { Hochkant = 0, Quer = 1, Hochkant180 = 2, Quer180 = 3 };
enum class PhotoOrder  : uint8_t { DatumAuf = 0, DatumAb = 1, NameAuf = 2, NameAb = 3 };
enum class PhotoFit    : uint8_t { Fuellen = 0, Einpassen = 1 };
enum class ViewMode    : uint8_t { Augen = 0, Bilderrahmen = 1 };

struct Settings {
  // Display
  Orientation ausrichtung = Orientation::Hochkant;   // Standard immer hochkant
  uint8_t  helligkeit = 80;          // 10..100 %
  // Bildschirmzeiten
  bool     ausAktiv = false;         // Vorschlag 22:00–07:00 ist eingetragen, aber aus
  uint16_t ausVon = 22 * 60;         // Minuten ab Mitternacht
  uint16_t ausBis = 7 * 60;
  uint16_t wachS = 180;              // 30..1800 s nach Berührung an
  // Bilderrahmen
  uint16_t intervallS = 30;          // 5..300 s
  PhotoOrder reihenfolge = PhotoOrder::DatumAuf;
  PhotoFit darstellung = PhotoFit::Fuellen;
  // Augen / Radar
  bool     radar = true;
  bool     spiegeln = false;
  uint32_t farbe = 0x00E5FF;         // RGB888
  // Ansicht
  ViewMode ansicht = ViewMode::Augen;
  // Wetter (Open-Meteo), Standard Flensburg
  String   wetterOrt = "Flensburg";
  float    wetterLat = 54.7833f;
  float    wetterLon = 9.4333f;
  // Lampe (home-lightcontroller auf dem Raspberry Pi)
  String   lampeAdresse = "";        // z. B. "192.168.178.20:8088" oder "smarthomev3.local:8088"
  uint32_t lampeFarbe = 0xFF9329;    // warmweiß
  String   lampeZiel = "all";        // "all" oder MAC eines Empfängers
  // Musik
  uint8_t  lautstaerke = 10;         // 0..21
  // Nachrichten per Sprachbefehl („Hi ESP“ → „newsletter“)
  bool     spracheAktiv = true;
  String   nachrichtenFeed = NEWS_FEED_DEFAULT;   // Podcast-RSS-Feed, neueste Folge wird gespielt
};

namespace settings {
void begin();                         // aus NVS laden
Settings get();                       // Kopie (thread-sicher)
void toJson(const Settings& s, JsonObject out);
// Prüft und übernimmt Änderungen aus JSON (nur vorhandene Felder). Fehler je Feld in errors.
bool applyJson(JsonObjectConst in, JsonObject errors);
void setView(ViewMode v);
void setVolume(uint8_t v);
uint32_t revision();                  // zählt bei jeder Änderung hoch (für Display-Task)

// WLAN-Zugangsdaten und PIN-Hash liegen im selben Namespace
bool hasWifi();
String wifiSsid();
String wifiPass();
void saveWifi(const String& ssid, const String& pass);
void factoryReset();                  // löscht WLAN, PIN und Einstellungen (Bilder bleiben)
bool forceSetup();                    // beim nächsten Start Einrichtung (WLAN neu), PIN bleibt
void setForceSetup(bool on);

String minutesToHHMM(uint16_t m);
bool parseHHMM(const char* s, uint16_t& out);
}
