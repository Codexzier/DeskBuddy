#include "web.h"
#include "config.h"
#include "settings.h"
#include "auth.h"
#include "net.h"
#include "photos.h"
#include "radar.h"
#include "ui.h"
#include "weather.h"
#include "music.h"
#include "lamp.h"
#include "voice.h"
#include "news.h"
#include "assets.h"
#include <ESPAsyncWebServer.h>
#include <AsyncJson.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <time.h>

namespace {
AsyncWebServer server(80);
uint32_t restartAt = 0;
const char* COOKIE = "db_sess";

void restartSoon(uint32_t ms) { restartAt = millis() + ms; }

// ----------------------------------------------------------------------------------- Hilfen

String cookieToken(AsyncWebServerRequest* req) {
  if (!req->hasHeader("Cookie")) return "";
  String c = req->header("Cookie");
  String key = String(COOKIE) + "=";
  int i = c.indexOf(key);
  if (i < 0) return "";
  int e = c.indexOf(';', i);
  String v = c.substring(i + key.length(), e < 0 ? c.length() : e);
  v.trim();
  return v;
}

bool authed(AsyncWebServerRequest* req) { return auth::sessionValid(cookieToken(req)); }

void sendError(AsyncWebServerRequest* req, int code, const String& msg) {
  AsyncJsonResponse* res = new AsyncJsonResponse();
  res->getRoot()["fehler"] = msg;
  res->setCode(code);
  res->setLength();
  req->send(res);
}

bool requireAuth(AsyncWebServerRequest* req) {
  if (authed(req)) return true;
  sendError(req, 401, "Bitte anmelden");
  return false;
}

bool setupAllowed() {
  net::Mode m = net::mode();
  return m == net::Mode::Setup || m == net::Mode::Fallback;
}

void sendOk(AsyncWebServerRequest* req) {
  AsyncJsonResponse* res = new AsyncJsonResponse();
  res->getRoot()["ok"] = true;
  res->setLength();
  req->send(res);
}

typedef std::function<void(AsyncWebServerRequest*, JsonVariant&)> JsonFn;
void onJson(const char* uri, WebRequestMethodComposite method, JsonFn fn) {
  auto* h = new AsyncCallbackJsonWebHandler(uri, fn);
  h->setMethod(method);
  h->setMaxContentLength(2048);
  server.addHandler(h);
}

String isoNow() {
  time_t t = time(nullptr);
  if (t < 1700000000) return "";
  struct tm tmv;
  localtime_r(&t, &tmv);
  char b[24];
  strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%S", &tmv);
  return b;
}

// ----------------------------------------------------------------------------------- Einrichtung

void routesSetup() {
  server.on("/api/setup/status", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!setupAllowed()) return sendError(req, 403, "Nur während der Einrichtung");
    AsyncJsonResponse* res = new AsyncJsonResponse();
    JsonObject r = res->getRoot().to<JsonObject>();
    String info;
    net::TestState st = net::testState(info);
    r["modus"] = net::mode() == net::Mode::Setup ? "einrichtung" : "rueckfall";
    r["pin_vorhanden"] = auth::hasPin();
    r["ap_ssid"] = net::apSsid();
    const char* names[] = {"leer", "laeuft", "ok", "fehler"};
    r["test"] = names[(int)st];
    r["info"] = info;
    r["ssid"] = net::testedSsid();
    res->setLength();
    req->send(res);
  });

  server.on("/api/setup/wlan-scan", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!setupAllowed()) return sendError(req, 403, "Nur während der Einrichtung");
    String list;
    bool done = net::scanResult(list);
    if (req->hasParam("neu")) net::startScan();
    String body = String("{\"fertig\":") + (done ? "true" : "false") + ",\"netze\":" + (done ? list : "[]") + "}";
    req->send(200, "application/json", body);
  });

  onJson("/api/setup/wlan", HTTP_POST, [](AsyncWebServerRequest* req, JsonVariant& json) {
    if (!setupAllowed()) return sendError(req, 403, "Nur während der Einrichtung");
    String ssid = json["ssid"] | "";
    String pass = json["passwort"] | "";
    if (ssid.isEmpty() || ssid.length() > 32) return sendError(req, 400, "Netzname fehlt");
    if (pass.length() > 63) return sendError(req, 400, "Passwort zu lang");
    net::startTest(ssid, pass);
    sendOk(req);
  });

  // Schritt 2: PIN festlegen (oder vorhandene PIN bestätigen, wenn nur das WLAN neu eingerichtet wird)
  onJson("/api/setup/pin", HTTP_POST, [](AsyncWebServerRequest* req, JsonVariant& json) {
    if (!setupAllowed()) return sendError(req, 403, "Nur während der Einrichtung");
    String info;
    if (net::testState(info) != net::TestState::Ok) return sendError(req, 409, "Zuerst WLAN verbinden");
    String pin = json["pin"] | "";
    if (auth::hasPin()) {
      String token;
      uint32_t lock = 0, age = 0;
      auto r = auth::login(pin, false, token, lock, age);
      if (r == auth::LoginResult::Locked) return sendError(req, 429, "Gesperrt für " + String(lock) + " s");
      if (r != auth::LoginResult::Ok) return sendError(req, 403, "PIN falsch");
    } else {
      String pin2 = json["pin2"] | "";
      if (!auth::pinFormatOk(pin)) return sendError(req, 400, "PIN muss 4 bis 8 Ziffern haben");
      if (pin != pin2) return sendError(req, 400, "PINs stimmen nicht überein");
      auth::setPin(pin);
    }
    settings::saveWifi(net::testedSsid(), net::testedPass());
    settings::setForceSetup(false);
    AsyncJsonResponse* res = new AsyncJsonResponse();
    JsonObject r = res->getRoot().to<JsonObject>();
    r["ok"] = true;
    r["ip"] = info;
    r["adresse"] = "http://" MDNS_NAME ".local";
    res->setLength();
    req->send(res);
    ui::showMessage("Fertig", "Neustart im WLAN...", 4000);
    restartSoon(3000);
  });
}

// ----------------------------------------------------------------------------------- Anmeldung

void routesAuth() {
  onJson("/api/login", HTTP_POST, [](AsyncWebServerRequest* req, JsonVariant& json) {
    String pin = json["pin"] | "";
    bool merken = json["merken"] | false;
    String token;
    uint32_t lock = 0, age = 0;
    auto r = auth::login(pin, merken, token, lock, age);
    if (r == auth::LoginResult::Locked) return sendError(req, 429, "Zu viele Fehlversuche. Gesperrt für " + String(lock) + " s");
    if (r == auth::LoginResult::Wrong) return sendError(req, 403, "PIN falsch");
    AsyncJsonResponse* res = new AsyncJsonResponse();
    res->getRoot()["ok"] = true;
    res->setLength();
    res->addHeader("Set-Cookie", String(COOKIE) + "=" + token + "; Path=/; Max-Age=" + String(age) +
                                     "; HttpOnly; SameSite=Strict");
    req->send(res);
  });

  server.on("/api/logout", HTTP_POST, [](AsyncWebServerRequest* req) {
    auth::logout(cookieToken(req));
    AsyncWebServerResponse* res = req->beginResponse(200, "application/json", "{\"ok\":true}");
    res->addHeader("Set-Cookie", String(COOKIE) + "=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict");
    req->send(res);
  });

  server.on("/api/abmelden-alle", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    auth::logoutAllExcept(cookieToken(req));
    sendOk(req);
  });

  onJson("/api/pin", HTTP_PUT, [](AsyncWebServerRequest* req, JsonVariant& json) {
    if (!requireAuth(req)) return;
    String alt = json["alt"] | "", neu = json["neu"] | "";
    if (!auth::checkPin(alt)) return sendError(req, 403, "Alte PIN falsch");
    if (!auth::pinFormatOk(neu)) return sendError(req, 400, "PIN muss 4 bis 8 Ziffern haben");
    String token = cookieToken(req);
    auth::setPin(neu);   // beendet alle Sitzungen …
    String t2;
    uint32_t l, age;
    auth::login(neu, true, t2, l, age);   // … und meldet dieses Gerät neu an
    AsyncJsonResponse* res = new AsyncJsonResponse();
    res->getRoot()["ok"] = true;
    res->setLength();
    res->addHeader("Set-Cookie", String(COOKIE) + "=" + t2 + "; Path=/; Max-Age=" + String(age) +
                                     "; HttpOnly; SameSite=Strict");
    req->send(res);
  });
}

// ----------------------------------------------------------------------------------- Status, Einstellungen

void routesSettings() {
  server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    AsyncJsonResponse* res = new AsyncJsonResponse();
    JsonObject r = res->getRoot().to<JsonObject>();
    Settings s = settings::get();
    r["ansicht"] = s.ansicht == ViewMode::Augen ? "augen" : "bilderrahmen";
    r["uhrzeit"] = isoNow();
    r["zeit_gueltig"] = net::timeValid();
    JsonObject w = r["wlan"].to<JsonObject>();
    w["ssid"] = WiFi.SSID();
    w["rssi"] = net::rssi();
    w["ip"] = net::staIp();
    w["rueckfall"] = net::mode() == net::Mode::Fallback;
    JsonObject sp = r["speicher"].to<JsonObject>();
    sp["ort"] = photos::onSd() ? "microSD" : "Flash";
    sp["gesamt"] = photos::totalBytes();
    sp["belegt"] = photos::usedBytes();
    r["bilder"] = photos::count();
    r["radar"] = radar::alive();
    r["version"] = FIRMWARE_VERSION;
    r["frei_heap"] = ESP.getFreeHeap();
    res->setLength();
    req->send(res);
  });

  server.on("/api/einstellungen", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    AsyncJsonResponse* res = new AsyncJsonResponse();
    settings::toJson(settings::get(), res->getRoot().to<JsonObject>());
    res->setLength();
    req->send(res);
  });

  onJson("/api/einstellungen", HTTP_PUT, [](AsyncWebServerRequest* req, JsonVariant& json) {
    if (!requireAuth(req)) return;
    AsyncJsonResponse* res = new AsyncJsonResponse();
    JsonObject root = res->getRoot().to<JsonObject>();
    JsonObject errors = root["fehler_felder"].to<JsonObject>();
    if (!json.is<JsonObject>() || !settings::applyJson(json.as<JsonObjectConst>(), errors)) {
      root["fehler"] = "Ungültige Werte";
      res->setCode(400);
    } else {
      root.remove("fehler_felder");
      settings::toJson(settings::get(), root);
    }
    res->setLength();
    req->send(res);
  });

  onJson("/api/ansicht", HTTP_POST, [](AsyncWebServerRequest* req, JsonVariant& json) {
    if (!requireAuth(req)) return;
    String a = json["ansicht"] | "";
    if (a == "augen") settings::setView(ViewMode::Augen);
    else if (a == "bilderrahmen") settings::setView(ViewMode::Bilderrahmen);
    else return sendError(req, 400, "augen oder bilderrahmen");
    sendOk(req);
  });

  server.on("/api/neustart", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    sendOk(req);
    ui::showMessage("Neustart", "", 3000);
    restartSoon(1000);
  });

  server.on("/api/wlan/neu", HTTP_POST, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    settings::setForceSetup(true);
    sendOk(req);
    ui::showMessage("WLAN neu einrichten", "Neustart...", 3000);
    restartSoon(1500);
  });

  onJson("/api/werkszustand", HTTP_POST, [](AsyncWebServerRequest* req, JsonVariant& json) {
    if (!requireAuth(req)) return;
    if (!auth::checkPin(json["pin"] | "")) return sendError(req, 403, "PIN falsch");
    sendOk(req);
    settings::factoryReset();
    ui::showMessage("Werkszustand", "Neustart...", 3000);
    restartSoon(1500);
  });
}

// ----------------------------------------------------------------------------------- Bilder

struct UploadState {
  bool authed;
  bool failed;
  char err[48];
  uint8_t parts;
};

UploadState* upState(AsyncWebServerRequest* req) {
  if (!req->_tempObject) {
    auto* s = (UploadState*)calloc(1, sizeof(UploadState));
    s->authed = authed(req);
    req->_tempObject = s;
  }
  return (UploadState*)req->_tempObject;
}

uint32_t uploadId(AsyncWebServerRequest* req) { return (uint32_t)(uintptr_t)req; }

void routesPhotos() {
  server.on("/api/bilder", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    AsyncJsonResponse* res = new AsyncJsonResponse();
    JsonObject r = res->getRoot().to<JsonObject>();
    photos::listJson(settings::get().reihenfolge, r["bilder"].to<JsonArray>());
    JsonObject sp = r["speicher"].to<JsonObject>();
    sp["ort"] = photos::onSd() ? "microSD" : "Flash";
    sp["gesamt"] = photos::totalBytes();
    sp["belegt"] = photos::usedBytes();
    res->setLength();
    req->send(res);
  });

  server.on(
      "/api/bilder", HTTP_POST,
      [](AsyncWebServerRequest* req) {
        UploadState* st = upState(req);
        if (!st->authed) {
          photos::discardUpload(uploadId(req));
          return sendError(req, 401, "Bitte anmelden");
        }
        if (st->failed) {
          photos::discardUpload(uploadId(req));
          return sendError(req, 400, st->err);
        }
        String name = req->hasParam("name", true) ? req->getParam("name", true)->value() : "";
        String aufg = req->hasParam("aufgenommen", true) ? req->getParam("aufgenommen", true)->value() : "";
        String err;
        uint32_t id = 0;
        if (!photos::commitUpload(uploadId(req), name, aufg, err, id)) return sendError(req, 400, err);
        AsyncJsonResponse* res = new AsyncJsonResponse();
        res->getRoot()["ok"] = true;
        res->getRoot()["id"] = id;
        res->setLength();
        req->send(res);
      },
      [](AsyncWebServerRequest* req, const String& filename, size_t index, uint8_t* data, size_t len, bool final) {
        UploadState* st = upState(req);
        if (!st->authed || st->failed) return;
        bool quer = filename.startsWith("quer");
        if (!quer && !filename.startsWith("hoch")) {
          st->failed = true;
          strlcpy(st->err, "Unbekannter Dateiteil", sizeof st->err);
          return;
        }
        if (index == 0) {
          if (photos::totalBytes() - photos::usedBytes() < PHOTO_MIN_FREE) {
            st->failed = true;
            strlcpy(st->err, "Speicher voll", sizeof st->err);
            return;
          }
          req->_tempFile = photos::fs().open(photos::tempPath(uploadId(req), quer), FILE_WRITE);
          if (!req->_tempFile) {
            st->failed = true;
            strlcpy(st->err, "Datei kann nicht angelegt werden", sizeof st->err);
            return;
          }
        }
        if (index + len > PHOTO_MAX_BYTES) {
          st->failed = true;
          strlcpy(st->err, "Datei größer als 200 KB", sizeof st->err);
          if (req->_tempFile) req->_tempFile.close();
          return;
        }
        if (len && req->_tempFile) req->_tempFile.write(data, len);
        if (final && req->_tempFile) {
          req->_tempFile.close();
          st->parts++;
        }
      });

  server.on("^\\/api\\/bilder\\/([0-9]+)$", HTTP_DELETE, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    uint32_t id = req->pathArg(0).toInt();
    if (!photos::remove(id)) return sendError(req, 404, "Bild nicht gefunden");
    sendOk(req);
  });

  server.on("^\\/bilder\\/([0-9]{4,}_[hq]\\.jpg)$", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    String p = String(PHOTO_DIR "/") + req->pathArg(0);
    if (!photos::fs().exists(p)) return sendError(req, 404, "Bild nicht gefunden");
    AsyncWebServerResponse* res = req->beginResponse(photos::fs(), p, "image/jpeg");
    res->addHeader("Cache-Control", "private, max-age=86400");
    req->send(res);
  });
}

// ----------------------------------------------------------------------------------- Wetter, Musik, Lampe

// Dateiname für FAT: nur ASCII, Umlaute umschreiben, Rest durch _ ersetzen
String safeMp3Name(const String& in) {
  String s = in;
  int slash = max(s.lastIndexOf('/'), s.lastIndexOf('\\'));
  if (slash >= 0) s = s.substring(slash + 1);
  const char* from[] = {"ä", "ö", "ü", "Ä", "Ö", "Ü", "ß"};
  const char* to[] = {"ae", "oe", "ue", "Ae", "Oe", "Ue", "ss"};
  for (int i = 0; i < 7; i++) s.replace(from[i], to[i]);
  String out;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    out += (isalnum((unsigned char)c) || strchr(" ._-()", c)) ? c : '_';
  }
  out.trim();
  String low = out;
  low.toLowerCase();
  if (!low.endsWith(".mp3") || out.length() < 5 || out.length() > 80 || out[0] == '.') return "";
  return out;
}

struct MusicUpload {
  bool authed;
  bool failed;
  char err[48];
  char name[84];
};

MusicUpload* musicState(AsyncWebServerRequest* req) {
  if (!req->_tempObject) {
    auto* s = (MusicUpload*)calloc(1, sizeof(MusicUpload));
    s->authed = authed(req);
    req->_tempObject = s;
  }
  return (MusicUpload*)req->_tempObject;
}

void routesExtras() {
  server.on("/api/wetter", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    AsyncJsonResponse* res = new AsyncJsonResponse();
    weather::toJson(res->getRoot().to<JsonObject>());
    res->setLength();
    req->send(res);
  });

  server.on("/api/musik", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    AsyncJsonResponse* res = new AsyncJsonResponse();
    JsonObject r = res->getRoot().to<JsonObject>();
    music::toJson(r);
    r["speicher_frei"] = photos::totalBytes() - photos::usedBytes();
    r["speicher_ort"] = photos::onSd() ? "microSD" : "Flash";
    res->setLength();
    req->send(res);
  });

  onJson("/api/musik/steuerung", HTTP_POST, [](AsyncWebServerRequest* req, JsonVariant& json) {
    if (!requireAuth(req)) return;
    String a = json["aktion"] | "";
    if (a == "play") music::play(json["index"] | 0);
    else if (a == "umschalten") music::togglePlay();
    else if (a == "vor") music::next();
    else if (a == "zurueck") music::prev();
    else if (a == "stopp") music::stop();
    else if (a == "lautstaerke") {
      int v = json["wert"] | -1;
      if (v < 0 || v > 21) return sendError(req, 400, "Lautstärke 0 bis 21");
      settings::setVolume(v);
    } else return sendError(req, 400, "Unbekannte Aktion");
    sendOk(req);
  });

  server.on(
      "/api/musik", HTTP_POST,
      [](AsyncWebServerRequest* req) {
        MusicUpload* st = musicState(req);
        if (!st->authed) return sendError(req, 401, "Bitte anmelden");
        if (st->failed || !st->name[0]) {
          if (st->name[0]) photos::fs().remove(String(MUSIC_DIR "/") + st->name + ".part");
          return sendError(req, 400, st->failed ? st->err : "Keine Datei");
        }
        String part = String(MUSIC_DIR "/") + st->name + ".part";
        String dest = String(MUSIC_DIR "/") + st->name;
        photos::fs().remove(dest);
        if (!photos::fs().rename(part, dest)) return sendError(req, 500, "Speichern fehlgeschlagen");
        music::rescan();
        sendOk(req);
      },
      [](AsyncWebServerRequest* req, const String& filename, size_t index, uint8_t* data, size_t len, bool final) {
        MusicUpload* st = musicState(req);
        if (!st->authed || st->failed) return;
        auto fail = [&](const char* msg) {
          st->failed = true;
          strlcpy(st->err, msg, sizeof st->err);
          if (req->_tempFile) req->_tempFile.close();
        };
        if (index == 0) {
          String name = safeMp3Name(filename);
          if (name.isEmpty()) return fail("Nur MP3-Dateien (.mp3)");
          strlcpy(st->name, name.c_str(), sizeof st->name);
          uint64_t freeB = photos::totalBytes() - photos::usedBytes();
          if (req->contentLength() > MUSIC_MAX_BYTES) return fail("Datei größer als 40 MB");
          if (req->contentLength() + 1024 * 1024 > freeB) return fail("Speicher voll");
          if (!photos::fs().exists(MUSIC_DIR)) photos::fs().mkdir(MUSIC_DIR);
          req->_tempFile = photos::fs().open(String(MUSIC_DIR "/") + name + ".part", FILE_WRITE);
          if (!req->_tempFile) return fail("Datei kann nicht angelegt werden");
        }
        if (index + len > MUSIC_MAX_BYTES) return fail("Datei größer als 40 MB");
        if (len && req->_tempFile && req->_tempFile.write(data, len) != len) return fail("Schreibfehler");
        if (final && req->_tempFile) req->_tempFile.close();
      });

  server.on("/api/musik", HTTP_DELETE, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    String name = req->hasParam("datei") ? safeMp3Name(req->getParam("datei")->value()) : "";
    if (name.isEmpty()) return sendError(req, 400, "Dateiname fehlt");
    String p = String(MUSIC_DIR "/") + name;
    if (!photos::fs().exists(p)) return sendError(req, 404, "Titel nicht gefunden");
    if (music::title() == name) music::stop();
    delay(50);
    photos::fs().remove(p);
    music::rescan();
    sendOk(req);
  });

  server.on("/api/lampe", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    AsyncJsonResponse* res = new AsyncJsonResponse();
    lamp::toJson(res->getRoot().to<JsonObject>());
    res->setLength();
    req->send(res);
  });

  onJson("/api/lampe", HTTP_POST, [](AsyncWebServerRequest* req, JsonVariant& json) {
    if (!requireAuth(req)) return;
    if (!lamp::configured()) return sendError(req, 409, "Lampe nicht eingerichtet");
    String a = json["aktion"] | "";
    if (a == "an") lamp::on();
    else if (a == "aus") lamp::off();
    else if (a == "umschalten") lamp::toggle();
    else if (a == "aktualisieren") lamp::refreshSoon();
    else if (a == "farbe") {
      String f = json["farbe"] | "";
      if (f.length() != 7 || f[0] != '#') return sendError(req, 400, "Farbe #RRGGBB");
      lamp::setColor(strtoul(f.c_str() + 1, nullptr, 16));
    } else if (a == "szene") {
      String id = json["id"] | "";
      if (id.isEmpty()) return sendError(req, 400, "Szene fehlt");
      lamp::startScene(id);
    } else return sendError(req, 400, "Unbekannte Aktion");
    sendOk(req);
  });

  // Nachrichten per Sprachbefehl
  server.on("/api/nachrichten", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!requireAuth(req)) return;
    AsyncJsonResponse* res = new AsyncJsonResponse();
    JsonObject o = res->getRoot().to<JsonObject>();
    news::toJson(o);
    voice::toJson(o["sprache"].to<JsonObject>());
    res->setLength();
    req->send(res);
  });
  onJson("/api/nachrichten", HTTP_POST, [](AsyncWebServerRequest* req, JsonVariant& json) {
    if (!requireAuth(req)) return;
    String a = json["aktion"] | "";
    if (a == "abspielen") {
      if (net::staIp().isEmpty()) return sendError(req, 409, "Kein WLAN – Nachrichten brauchen Internet");
      news::request();
    } else if (a == "stopp") news::stop();
    else return sendError(req, 400, "Unbekannte Aktion");
    sendOk(req);
  });
}

// ----------------------------------------------------------------------------------- Seiten

// Webseite liegt gzip-komprimiert in der Firmware (tools/embed_assets.py), nicht im LittleFS
void sendAsset(AsyncWebServerRequest* req, const char* path) {
  const EmbeddedAsset* a = assets::web(path);
  if (!a) return req->send(404, "text/plain", "Nicht gefunden");
  AsyncWebServerResponse* r = req->beginResponse(200, a->mime, a->data, a->len);
  if (a->gzip) r->addHeader("Content-Encoding", "gzip");
  r->addHeader("Cache-Control", "no-cache");
  req->send(r);
}

void routesPages() {
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    sendAsset(req, net::mode() == net::Mode::Setup ? "/setup.html" : "/index.html");
  });
  server.on("/einrichtung", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!setupAllowed()) return req->redirect("/");
    sendAsset(req, "/setup.html");
  });
  for (size_t i = 0; i < assets::webCount(); i++) {
    const char* path = assets::webAt(i).path;
    server.on(path, HTTP_GET, [path](AsyncWebServerRequest* req) { sendAsset(req, path); });
  }

  server.onNotFound([](AsyncWebServerRequest* req) {
    // Captive Portal: fremde Adressen im Access Point auf die Einrichtung umleiten
    if (net::apActive()) {
      String host = req->host();
      String ap = WiFi.softAPIP().toString();
      if (host != ap && host != MDNS_NAME ".local" && host != net::staIp()) {
        return req->redirect("http://" + ap + "/");
      }
    }
    if (req->url().startsWith("/api/")) return sendError(req, 404, "Unbekannt");
    req->send(404, "text/plain", "Nicht gefunden");
  });
}

}  // namespace

namespace web {

void begin() {
  routesSetup();
  routesAuth();
  routesSettings();
  routesPhotos();
  routesExtras();
  routesPages();
  server.begin();
}

void loop() {
  if (restartAt && (int32_t)(millis() - restartAt) >= 0) ESP.restart();
}

}  // namespace web
