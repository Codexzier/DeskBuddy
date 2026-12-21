#include "radar.h"
#include "config.h"
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {
SemaphoreHandle_t mtx;
radar::Reading last;

// RD-03D: oberstes Bit gesetzt = positiv, sonst negativ; untere 15 Bit = Betrag (kein Zweierkomplement)
int16_t decode(uint8_t lo, uint8_t hi) {
  uint16_t raw = lo | (hi << 8);
  int16_t mag = raw & 0x7FFF;
  return (raw & 0x8000) ? mag : -mag;
}

void sendMultiTarget() {
  const uint8_t cmd[] = {0xFD, 0xFC, 0xFB, 0xFA, 0x02, 0x00, 0x90, 0x00, 0x04, 0x03, 0x02, 0x01};
  Serial0.write(cmd, sizeof cmd);
}

void task(void*) {
  vTaskDelay(pdMS_TO_TICKS(500));   // ROM-Bootausgabe auf GPIO 43 abwarten
  sendMultiTarget();
  vTaskDelay(pdMS_TO_TICKS(50));
  sendMultiTarget();

  uint8_t buf[30];
  size_t pos = 0;
  static const uint8_t HEAD[4] = {0xAA, 0xFF, 0x03, 0x00};
  for (;;) {
    while (Serial0.available()) {
      uint8_t c = Serial0.read();
      if (pos < 4) {
        // Kopf synchronisieren
        if (c == HEAD[pos]) buf[pos++] = c;
        else pos = (c == HEAD[0]) ? 1 : 0;
        if (pos == 1) buf[0] = c;
        continue;
      }
      buf[pos++] = c;
      if (pos == sizeof buf) {
        pos = 0;
        if (buf[28] != 0x55 || buf[29] != 0xCC) continue;
        radar::Reading r;
        for (int i = 0; i < 3; i++) {
          const uint8_t* p = buf + 4 + i * 8;
          bool empty = true;
          for (int k = 0; k < 8; k++) empty &= p[k] == 0;
          r.t[i].valid = !empty;
          if (!empty) {
            r.t[i].x = decode(p[0], p[1]);
            r.t[i].y = decode(p[2], p[3]);
            r.t[i].speed = decode(p[4], p[5]);
          }
        }
        r.atMs = millis();
        xSemaphoreTake(mtx, portMAX_DELAY);
        last = r;
        xSemaphoreGive(mtx);
      }
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}
}  // namespace

namespace radar {

void begin() {
  mtx = xSemaphoreCreateMutex();
  Serial0.setRxBufferSize(1024);
  Serial0.begin(RADAR_BAUD, SERIAL_8N1, PIN_RADAR_RX, PIN_RADAR_TX);
  xTaskCreatePinnedToCore(task, "radar", 3072, nullptr, 3, nullptr, 0);
}

Reading latest() {
  xSemaphoreTake(mtx, portMAX_DELAY);
  Reading r = last;
  xSemaphoreGive(mtx);
  return r;
}

bool alive() {
  Reading r = latest();
  return r.atMs && millis() - r.atMs < 2000;
}

bool nearest(Target& out) {
  Reading r = latest();
  if (!r.atMs || millis() - r.atMs > 500) return false;
  int32_t best = INT32_MAX;
  for (auto& t : r.t) {
    if (!t.valid) continue;
    int32_t d = (int32_t)t.x * t.x + (int32_t)t.y * t.y;
    if (d < best) { best = d; out = t; }
  }
  return best != INT32_MAX;
}

}  // namespace radar
