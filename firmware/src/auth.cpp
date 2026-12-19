#include "auth.h"
#include "config.h"
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/pkcs5.h>
#include <mbedtls/md.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {
Preferences prefs;
SemaphoreHandle_t mtx;

struct Session {
  char token[33] = {0};
  uint32_t expiresAt = 0;   // Sekunden seit Start (millis()/1000)
};
Session sessions[SESSION_MAX];

uint8_t failCount = 0;
uint32_t lockUntil = 0;     // Sekunden seit Start
uint32_t lockSeconds = 60;
volatile bool wrongPinFlag = false;

uint32_t nowS() { return millis() / 1000; }

void derive(const String& pin, const uint8_t* salt, uint32_t rounds, uint8_t out[32]) {
  mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256, (const unsigned char*)pin.c_str(), pin.length(),
                                salt, 16, rounds, 32, out);
}

bool constEq(const uint8_t* a, const uint8_t* b, size_t n) {
  uint8_t d = 0;
  for (size_t i = 0; i < n; i++) d |= a[i] ^ b[i];
  return d == 0;
}

void newToken(char out[33]) {
  uint8_t r[16];
  esp_fill_random(r, sizeof r);
  for (int i = 0; i < 16; i++) sprintf(out + 2 * i, "%02x", r[i]);
  out[32] = 0;
}
}  // namespace

namespace auth {

void begin() {
  mtx = xSemaphoreCreateMutex();
  prefs.begin("deskbuddy", false);
}

bool hasPin() { return prefs.getBytesLength("pin_hash") == 32 && prefs.getBytesLength("pin_salt") == 16; }

bool pinFormatOk(const String& pin) {
  if (pin.length() < PIN_MIN_LEN || pin.length() > PIN_MAX_LEN) return false;
  for (char c : pin) if (c < '0' || c > '9') return false;
  return true;
}

bool isTrivialPin(const String& pin) {
  bool same = true, up = true, down = true;
  for (size_t i = 1; i < pin.length(); i++) {
    same &= pin[i] == pin[0];
    up &= pin[i] == pin[i - 1] + 1;
    down &= pin[i] == pin[i - 1] - 1;
  }
  return same || up || down;
}

void setPin(const String& pin) {
  uint8_t salt[16], hash[32];
  esp_fill_random(salt, sizeof salt);
  derive(pin, salt, PIN_PBKDF2_ROUNDS, hash);
  prefs.putBytes("pin_salt", salt, 16);
  prefs.putBytes("pin_hash", hash, 32);
  prefs.putUInt("pin_iter", PIN_PBKDF2_ROUNDS);
  xSemaphoreTake(mtx, portMAX_DELAY);
  for (auto& s : sessions) s = Session();
  xSemaphoreGive(mtx);
}

bool checkPin(const String& pin) {
  if (!hasPin() || !pinFormatOk(pin)) return false;
  uint8_t salt[16], stored[32], calc[32];
  prefs.getBytes("pin_salt", salt, 16);
  prefs.getBytes("pin_hash", stored, 32);
  derive(pin, salt, prefs.getUInt("pin_iter", PIN_PBKDF2_ROUNDS), calc);
  return constEq(stored, calc, 32);
}

LoginResult login(const String& pin, bool remember, String& token, uint32_t& lockLeft, uint32_t& maxAge) {
  uint32_t now = nowS();
  if (now < lockUntil) {
    lockLeft = lockUntil - now;
    return LoginResult::Locked;
  }
  if (!checkPin(pin)) {
    wrongPinFlag = true;
    if (++failCount >= LOGIN_MAX_FAILS) {
      lockUntil = now + lockSeconds;
      lockLeft = lockSeconds;
      lockSeconds = min<uint32_t>(lockSeconds * 2, 3600);   // 1 min, 2 min, 4 min … max. 1 h
      failCount = 0;
      return LoginResult::Locked;
    }
    return LoginResult::Wrong;
  }
  failCount = 0;
  lockSeconds = 60;
  maxAge = remember ? SESSION_LONG_S : SESSION_SHORT_S;

  xSemaphoreTake(mtx, portMAX_DELAY);
  // freien oder ältesten Platz nehmen
  Session* slot = &sessions[0];
  for (auto& s : sessions) {
    if (s.token[0] == 0 || s.expiresAt <= now) { slot = &s; break; }
    if (s.expiresAt < slot->expiresAt) slot = &s;
  }
  newToken(slot->token);
  slot->expiresAt = now + maxAge;
  token = slot->token;
  xSemaphoreGive(mtx);
  return LoginResult::Ok;
}

bool sessionValid(const String& token) {
  if (token.length() != 32) return false;
  uint32_t now = nowS();
  bool ok = false;
  xSemaphoreTake(mtx, portMAX_DELAY);
  for (auto& s : sessions) {
    if (s.token[0] && s.expiresAt > now && token.equals(s.token)) { ok = true; break; }
  }
  xSemaphoreGive(mtx);
  return ok;
}

void logout(const String& token) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  for (auto& s : sessions) if (token.equals(s.token)) s = Session();
  xSemaphoreGive(mtx);
}

void logoutAllExcept(const String& token) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  for (auto& s : sessions) if (!token.equals(s.token)) s = Session();
  xSemaphoreGive(mtx);
}

bool consumeWrongPinFlag() {
  bool f = wrongPinFlag;
  wrongPinFlag = false;
  return f;
}

}  // namespace auth
