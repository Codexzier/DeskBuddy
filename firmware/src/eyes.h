#pragma once
#include <LovyanGFX.hpp>

// Animierte Augen im Stil von Roboteraugen: zwei abgerundete Flächen, die blinzeln,
// der Person folgen (Radar) und Stimmungen zeigen.
class Eyes {
 public:
  // gaze: -1 (links) … +1 (rechts); distM: Abstand in Metern (nur gültig mit hasTarget)
  void update(uint32_t nowMs, bool hasTarget, float gaze, float distM);
  void draw(LGFX_Sprite& spr, uint32_t rgb888);

 private:
  float gazeX = 0, targetGaze = 0;
  float scale = 1.0f, targetScale = 1.0f;
  float lid = 0;                 // 0 = offen, 1 = halb geschlossen (müde)
  float blink = 0;               // 0..1 Blinzeln
  uint32_t lastMs = 0;
  uint32_t nextBlinkMs = 2000;
  uint32_t blinkStartMs = 0;
  uint32_t lastTargetMs = 0;
  uint32_t surpriseUntilMs = 0;
  uint32_t nextGlanceMs = 0;
  bool hadTarget = false;
};
