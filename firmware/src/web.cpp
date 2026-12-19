#include "web.h"
#include "config.h"
#include "settings.h"
#include "auth.h"
#include "net.h"
#include "photos.h"
#include "radar.h"
#include "ui.h"
#include <ESPAsyncWebServer.h>
#include <AsyncJson.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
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

// ----------------------------------------------------------------------------------- Seiten

void routesPages() {
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* req) {
    const char* page = net::mode() == net::Mode::Setup ? "/www/setup.html" : "/www/index.html";
    req->send(LittleFS, page, "text/html");
  });
  server.on("/einrichtung", HTTP_GET, [](AsyncWebServerRequest* req) {
    if (!setupAllowed()) return req->redirect("/");
    req->send(LittleFS, "/www/setup.html", "text/html");
  });
  server.serveStatic("/", LittleFS, "/www/").setCacheControl("no-cache");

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
  routesPages();
  server.begin();
}

void loop() {
  if (restartAt && (int32_t)(millis() - restartAt) >= 0) ESP.restart();
}

}  // namespace web
