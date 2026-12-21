#include "eyes.h"
#include <esp_random.h>

namespace {
float approach(float cur, float target, float rate, float dt) {
  float k = 1.0f - expf(-rate * dt);
  return cur + (target - cur) * k;
}
uint32_t rnd(uint32_t lo, uint32_t hi) { return lo + esp_random() % (hi - lo + 1); }
}

void Eyes::update(uint32_t now, bool hasTarget, float gaze, float distM) {
  float dt = lastMs ? (now - lastMs) / 1000.0f : 0.03f;
  if (dt > 0.2f) dt = 0.2f;
  lastMs = now;

  if (hasTarget) {
    if (!hadTarget && lastTargetMs && now - lastTargetMs > 60000) surpriseUntilMs = now + 1200;
    lastTargetMs = now;
    targetGaze = gaze;
    // nah: groß, fern: kleiner
    float d = distM < 0.5f ? 0.5f : (distM > 3.0f ? 3.0f : distM);
    targetScale = 1.15f - (d - 0.5f) * 0.1f;
  } else {
    uint32_t since = lastTargetMs ? now - lastTargetMs : UINT32_MAX;
    if (since > 3000) {
      // langsam zur Mitte, gelegentliche Blicke zur Seite
      if (now >= nextGlanceMs) {
        targetGaze = (esp_random() % 3 == 0) ? ((int)(esp_random() % 200) - 100) / 140.0f : 0.0f;
        nextGlanceMs = now + rnd(2500, 6000);
      }
      targetScale = 1.0f;
    }
  }
  hadTarget = hasTarget;

  bool sleepy = !hasTarget && (lastTargetMs == 0 ? now > 300000 : now - lastTargetMs > 300000);
  lid = approach(lid, sleepy ? 1.0f : 0.0f, 1.5f, dt);
  float sc = targetScale * (now < surpriseUntilMs ? 1.2f : 1.0f);
  scale = approach(scale, sc, 6.0f, dt);
  gazeX = approach(gazeX, targetGaze, hasTarget ? 5.0f : 2.0f, dt);

  // Blinzeln alle 3–7 s, dauert 180 ms
  if (now >= nextBlinkMs) {
    blinkStartMs = now;
    nextBlinkMs = now + rnd(3000, 7000);
  }
  uint32_t b = now - blinkStartMs;
  blink = (blinkStartMs && b < 180) ? (b < 90 ? b / 90.0f : (180 - b) / 90.0f) : 0.0f;
}

void Eyes::draw(LGFX_Sprite& spr, uint32_t rgb) {
  const int W = spr.width(), H = spr.height();
  spr.fillScreen(TFT_BLACK);
  uint16_t col = spr.color888((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);

  const int base = (W < H ? W : H);
  int ew = (int)(base * 0.30f * scale);
  int eh = (int)(base * 0.36f * scale);
  int gap = (int)(base * 0.12f);
  int shift = (int)(gazeX * W * 0.16f);
  int cy = H / 2;

  int openH = (int)(eh * (1.0f - blink));
  if (openH < 4) openH = 4;
  int radius = ew / 4;

  for (int i = 0; i < 2; i++) {
    int cx = W / 2 + (i == 0 ? -(gap / 2 + ew / 2) : (gap / 2 + ew / 2)) + shift;
    int x = cx - ew / 2, y = cy - openH / 2;
    spr.fillRoundRect(x, y, ew, openH, openH < radius * 2 ? openH / 2 : radius, col);
    // müdes Lid: obere Hälfte abdecken
    if (lid > 0.02f) {
      int cover = (int)(openH * 0.5f * lid);
      spr.fillRect(x - 2, y - 2, ew + 4, cover + 2, TFT_BLACK);
    }
  }
}
