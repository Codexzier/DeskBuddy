#pragma once
#include <Arduino.h>

// PIN-Zugang: PIN als PBKDF2-Hash im NVS, Sitzungen als Zufalls-Token im RAM, Sperre nach Fehlversuchen.
namespace auth {
void begin();
bool hasPin();
bool pinFormatOk(const String& pin);          // 4..8 Ziffern
bool isTrivialPin(const String& pin);         // 0000, 1234 … (nur Warnung)
void setPin(const String& pin);               // speichert Hash, beendet alle Sitzungen
bool checkPin(const String& pin);             // ohne Sperrlogik (z. B. PIN ändern)

enum class LoginResult { Ok, Wrong, Locked };
// Prüft die PIN mit Sperrlogik. Bei Ok steht das neue Token in token.
LoginResult login(const String& pin, bool remember, String& token, uint32_t& lockSeconds, uint32_t& maxAge);
bool sessionValid(const String& token);
void logout(const String& token);
void logoutAllExcept(const String& token);
bool consumeWrongPinFlag();                   // für Hinweis „Falsche PIN“ am Display
}
