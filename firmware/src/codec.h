#pragma once
// Audio-Codec ES8311 (I2C 0x18 am Bus 16/15, gemeinsam mit dem Touch-Controller).
// Wird einmal beim Start konfiguriert, bevor die Display-Task den Bus für den Touch nutzt.
namespace codec {
bool begin();   // true = Codec antwortet und ist konfiguriert
}
