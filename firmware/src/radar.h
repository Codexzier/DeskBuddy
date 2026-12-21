#pragma once
#include <Arduino.h>

// Radar RD-03D an UART0 (UART-Buchse). Liest Datenrahmen in einer eigenen Task (Kern 0).
namespace radar {
struct Target {
  bool valid = false;
  int16_t x = 0;       // mm, links negativ
  int16_t y = 0;       // mm, Abstand nach vorn
  int16_t speed = 0;
};
struct Reading {
  Target t[3];
  uint32_t atMs = 0;   // Zeitpunkt des letzten gültigen Rahmens (0 = noch nie)
};

void begin();
Reading latest();
bool alive();          // in den letzten 2 s Rahmen empfangen
// Nächstes Ziel; false, wenn keins
bool nearest(Target& out);
}
