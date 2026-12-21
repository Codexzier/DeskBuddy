#pragma once
#include <Arduino.h>
#include <FS.h>
#include <ArduinoJson.h>
#include <vector>
#include "settings.h"

// Bilder für den Bilderrahmen: je Bild zwei Fassungen (hochkant 240×320, quer 320×240),
// gespeichert auf microSD (bevorzugt) oder LittleFS, Index in /bilder/index.json.
namespace photos {
struct Photo {
  uint32_t id;
  String name;          // Originaldateiname
  String aufgenommen;   // ISO-Datum aus EXIF oder Dateidatum
  String hochgeladen;
  uint32_t kb;
};

void begin();
bool onSd();                         // true = microSD, false = LittleFS
fs::FS& fs();
uint64_t totalBytes();
uint64_t usedBytes();
size_t count();
uint32_t revision();

String fileName(uint32_t id, bool quer);   // z. B. "0012_q.jpg"
String path(uint32_t id, bool quer);       // z. B. "/bilder/0012_q.jpg"

void listJson(PhotoOrder order, JsonArray out);
std::vector<uint32_t> orderedIds(PhotoOrder order);

// Upload: Teildateien schreiben, dann übernehmen
String tempPath(uint32_t uploadId, bool quer);
// Prüft beide Teildateien (JPEG baseline, Maße, Größe) und legt das Bild an. Fehlertext in err.
bool commitUpload(uint32_t uploadId, const String& name, const String& aufgenommen, String& err, uint32_t& newId);
void discardUpload(uint32_t uploadId);
bool remove(uint32_t id);
bool exists(uint32_t id);

// Sperre für Dateizugriffe (Upload im Web-Task, Anzeige im Display-Task)
void lock();
void unlock();
}
