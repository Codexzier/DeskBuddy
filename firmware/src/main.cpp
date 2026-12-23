// DeskBuddy – Firmware für Freenove ESP32-S3 Display 2,8" (FNK0104B)
// Doku: docs/WEBOBERFLAECHE.md, docs/KONZEPT.md, docs/HARDWARE.md
#include <Arduino.h>
#include <LittleFS.h>
#include "config.h"
#include "settings.h"
#include "auth.h"
#include "net.h"
#include "photos.h"
#include "radar.h"
#include "ui.h"
#include "web.h"
#include "music.h"
#include "weather.h"
#include "lamp.h"
#include "voice.h"
#include "news.h"
#include "assets.h"

static uint32_t bootPressedSince = 0;
static uint32_t lastBootRelease = 0;
static bool resetAsked = false;

void setup() {
  pinMode(PIN_AMP_EN, OUTPUT);
  digitalWrite(PIN_AMP_EN, HIGH);   // Verstärker aus, bis der Player ihn braucht
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);

  Serial.begin(115200);
  log_i("DeskBuddy %s startet", FIRMWARE_VERSION);

  if (!LittleFS.begin(true)) log_e("LittleFS nicht verfügbar");
  else assets::installFiles(LittleFS);   // Hinweistöne aus der Firmware, alte /www entfernen
  settings::begin();
  auth::begin();
  photos::begin();
  radar::begin();
  ui::initDisplay();
  music::begin();     // Codec über den I2C-Bus des Touch, deshalb nach initDisplay() und vor ui::start()
  voice::begin();     // Mikrofon übernimmt die Takt-Pins, solange nichts abgespielt wird
  news::begin();
  weather::begin();
  lamp::begin();
  ui::start();        // erst nach den Modulen, deren Daten die Display-Task liest

  // Ohne PIN gilt die Einrichtung als nicht abgeschlossen
  bool forceSetup = settings::forceSetup() || !auth::hasPin();
  net::begin(forceSetup);
  web::begin();
}

void loop() {
  net::loop();
  web::loop();

  // BOOT-Taste: kurz = Nachrichten stoppen bzw. Lampe umschalten, 10 s halten = Werkszustand (mit Bestätigung am Display)
  if (digitalRead(PIN_BOOT_BTN) == LOW) {
    if (!bootPressedSince) bootPressedSince = millis();
    if (!resetAsked && millis() - bootPressedSince > FACTORY_RESET_HOLD_MS) {
      resetAsked = true;
      ui::requestFactoryResetConfirm();
    }
  } else {
    // kurzer Druck: laufende Nachrichten stoppen, sonst Lampe umschalten
    if (bootPressedSince && !resetAsked) {
      uint32_t held = millis() - bootPressedSince;
      if (held > 40 && held < 1000 && millis() - lastBootRelease > 300) {
        if (news::active()) news::stop();
        else lamp::toggle();
      }
      lastBootRelease = millis();
    }
    bootPressedSince = 0;
    resetAsked = false;
  }
  delay(5);
}
