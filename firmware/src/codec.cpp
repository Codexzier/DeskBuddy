// ES8311-Initialisierung nach dem Espressif-Treiber (Apache-2.0), den auch das Freenove-Beispiel
// Sketch_07.1_Music nutzt: MCLK vom Pin, 16 Bit, I2S-Slave, DAC an, Ausgang an,
// ADC für das Mikrofon an.
// Die I2C-Zugriffe laufen über den I2C-Treiber von LovyanGFX, der auch den Touch bedient.
#include "codec.h"
#include "config.h"
#include <Arduino.h>
#include <LovyanGFX.hpp>

namespace {
// Verstärkung des Mikrofons in 6-dB-Schritten (0..7). Erkennt das Gerät „Hi ESP“ schlecht, hier anpassen:
// zu leise → größer, Übersteuerung (Erkennung nur aus der Ferne) → kleiner.
const uint8_t MIC_DIGITAL_GAIN = 3;   // 18 dB
const int PORT = 0;
const int ADDR = 0x18;

bool wr(uint8_t reg, uint8_t val) { return (bool)lgfx::i2c::writeRegister8(PORT, ADDR, reg, val, 0, 100000); }

bool rd(uint8_t reg, uint8_t& val) {
  auto r = lgfx::i2c::readRegister8(PORT, ADDR, reg, 100000);
  if (!r) return false;
  val = r.value();
  return true;
}

bool rmw(uint8_t reg, uint8_t keepMask, uint8_t set) {
  uint8_t v;
  if (!rd(reg, v)) return false;
  return wr(reg, (v & keepMask) | set);
}

// Teiler für MCLK = 256 × Abtastrate. Laut Koeffiziententabelle des Treibers sind die Werte für dieses
// Verhältnis bei 16, 22,05, 32, 44,1 und 48 kHz gleich, der Codec muss bei Titelwechseln nicht neu gestellt werden.
bool sampleConfig() {
  const uint8_t preDiv = 0x01, preMulti = 0x00, adcDiv = 0x01, dacDiv = 0x01, fsMode = 0x00;
  const uint8_t lrckH = 0x00, lrckL = 0xFF, bclkDiv = 0x04, adcOsr = 0x10, dacOsr = 0x10;
  return rmw(0x02, 0x07, ((preDiv - 1) << 5) | (preMulti << 3)) &&
         wr(0x03, (fsMode << 6) | adcOsr) &&
         wr(0x04, dacOsr) &&
         wr(0x05, ((adcDiv - 1) << 4) | (dacDiv - 1)) &&
         rmw(0x06, 0xE0, bclkDiv - 1) &&
         rmw(0x07, 0xC0, lrckH) &&
         wr(0x08, lrckL);
}
}  // namespace

namespace codec {

bool begin() {
  lgfx::i2c::init(PORT, PIN_I2C_SDA, PIN_I2C_SCL);
  // Reset und Einschalten
  if (!wr(0x00, 0x1F)) {
    log_e("ES8311 antwortet nicht");
    return false;
  }
  delay(20);
  bool ok = wr(0x00, 0x00) && wr(0x00, 0x80);
  // Takt: MCLK vom Pin, alle Takte an, BCLK nicht invertiert
  ok = ok && wr(0x01, 0x3F) && rmw(0x06, (uint8_t)~(1 << 5), 0) && sampleConfig();
  // Format: Slave, I2S, 16 Bit ein/aus
  ok = ok && rmw(0x00, 0xBF, 0) && wr(0x09, 3 << 2) && wr(0x0A, 3 << 2);
  // Analogteil, DAC und Ausgang einschalten
  ok = ok && wr(0x0D, 0x01) && wr(0x0E, 0x02) && wr(0x12, 0x00) && wr(0x13, 0x10) && wr(0x1C, 0x6A) &&
       wr(0x37, 0x08);
  // DAC-Lautstärke fest auf 85 %, geregelt wird digital im Player
  ok = ok && wr(0x32, 85 * 256 / 100 - 1);
  // Mikrofon für die Spracherkennung: analoger Eingang MIC1P, PGA 30 dB, digital +MIC_DIGITAL_GAIN × 6 dB, ADC-Pegel 0 dB
  ok = ok && wr(0x14, 0x1A) && wr(0x16, MIC_DIGITAL_GAIN) && wr(0x17, 0xBF);
  if (!ok) log_e("ES8311: Konfiguration unvollständig");
  return ok;
}

}  // namespace codec
