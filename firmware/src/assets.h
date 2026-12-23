#pragma once
// Eingebettete Dateien: Webseite (gzip, direkt aus dem Programm-Flash) und Hinweistöne.
// Erzeugt beim Build von tools/embed_assets.py aus data/www und data/sounds.
#include <Arduino.h>
#include <FS.h>

struct EmbeddedAsset {
  const char* path;      // z. B. "/index.html" oder "/sounds/fehler.wav"
  const char* mime;
  const uint8_t* data;
  size_t len;
  bool gzip;
};

namespace assets {

const EmbeddedAsset* web(const char* path);   // Datei der Webseite oder nullptr
size_t webCount();
const EmbeddedAsset& webAt(size_t i);

// Schreibt die Hinweistöne ins Dateisystem, wenn sie fehlen oder sich geändert haben,
// und entfernt die alte Webseite (/www) aus Versionen, die sie noch im LittleFS hatten.
void installFiles(fs::FS& fs);

}  // namespace assets
