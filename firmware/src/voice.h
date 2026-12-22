#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

// Spracherkennung (ESP-SR): Wake-Word „Hi ESP“, danach der Befehl „newsletter“.
//
// Mikrofon und Lautsprecher hängen am selben Codec und an denselben Takt-Pins (MCLK, BCLK, WS).
// Der Player nutzt I2S0 (nur Senden), das Mikrofon I2S1 (nur Empfangen). Wer gerade die Takte ausgibt,
// wird über die GPIO-Matrix umgeschaltet: während einer Wiedergabe der Player, sonst das Mikrofon.
namespace voice {
enum class State : uint8_t { Aus, ModellFehlt, Fehler, Startet, Lauscht, Hoert, Pausiert };

void begin();         // nach music::begin(); lädt die Modelle in einer eigenen Task
void releaseMic();    // vor jeder Wiedergabe (aus der Musik-Task): Takte an I2S0, Erkennung ruht
void reclaimMic();    // nach der Wiedergabe: Takte zurück an das Mikrofon, Erkennung läuft weiter
State state();
void toJson(JsonObject out);
}
