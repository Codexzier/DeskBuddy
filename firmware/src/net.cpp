#include "net.h"
#include "config.h"
#include "settings.h"
#include <WiFi.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <esp_random.h>
#include <time.h>
#include <ArduinoJson.h>

namespace {
net::Mode curMode = net::Mode::Connecting;   // bis net::begin() entscheidet
DNSServer dns;
bool apOn = false;
String apName, apPw;
uint32_t connectStart = 0;

net::TestState tState = net::TestState::Idle;
String tSsid, tPass, tReason;
uint32_t tStart = 0;

bool mdnsStarted = false;

String randomPass() {
  // ohne leicht verwechselbare Zeichen (0/O, 1/l/I)
  const char* chars = "abcdefghjkmnpqrstuvwxyz23456789";
  String p;
  for (int i = 0; i < 8; i++) p += chars[esp_random() % strlen(chars)];
  return p;
}

void startAp() {
  if (apOn) return;
  if (apName.isEmpty()) {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char n[20];
    snprintf(n, sizeof n, "DeskBuddy-%02X%02X", mac[4], mac[5]);
    apName = n;
    apPw = randomPass();
  }
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(apName.c_str(), apPw.c_str());
  dns.setErrorReplyCode(DNSReplyCode::NoError);
  dns.start(53, "*", WiFi.softAPIP());
  apOn = true;
  log_i("Access Point %s an, IP %s", apName.c_str(), WiFi.softAPIP().toString().c_str());
}

void stopAp() {
  if (!apOn) return;
  dns.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  apOn = false;
}

void startMdns() {
  if (mdnsStarted) return;
  if (MDNS.begin(MDNS_NAME)) {
    MDNS.addService("http", "tcp", 80);
    mdnsStarted = true;
  }
}

void startSta() {
  WiFi.setAutoReconnect(true);
  WiFi.begin(settings::wifiSsid().c_str(), settings::wifiPass().c_str());
  connectStart = millis();
  curMode = net::Mode::Connecting;
}
}  // namespace

namespace net {

void begin(bool forceSetup) {
  WiFi.persistent(false);   // Zugangsdaten liegen in unserem NVS-Namespace
  WiFi.setHostname(MDNS_NAME);
  configTzTime(TZ_EUROPE_BERLIN, NTP_SERVER);
  if (forceSetup || !settings::hasWifi()) {
    curMode = Mode::Setup;
    startAp();
    WiFi.scanNetworks(true);
  } else {
    WiFi.mode(WIFI_STA);
    startSta();
  }
}

void loop() {
  if (apOn) dns.processNextRequest();

  // Verbindungstest während der Einrichtung
  if (tState == TestState::Running) {
    wl_status_t st = WiFi.status();
    if (st == WL_CONNECTED) {
      tState = TestState::Ok;
      tReason = WiFi.localIP().toString();
    } else if (st == WL_CONNECT_FAILED || millis() - tStart > 15000) {
      tState = TestState::Failed;
      tReason = (st == WL_NO_SSID_AVAIL) ? "Netz nicht erreichbar" : "Passwort falsch oder Netz nicht erreichbar";
      WiFi.disconnect(false);
    } else if (st == WL_NO_SSID_AVAIL && millis() - tStart > 6000) {
      tState = TestState::Failed;
      tReason = "Netz nicht erreichbar";
      WiFi.disconnect(false);
    }
  }

  switch (curMode) {
    case Mode::Connecting:
      if (WiFi.status() == WL_CONNECTED) {
        curMode = Mode::Online;
        startMdns();
        log_i("WLAN verbunden, IP %s", WiFi.localIP().toString().c_str());
      } else if (millis() - connectStart > WLAN_FALLBACK_MS) {
        curMode = Mode::Fallback;
        startAp();   // Station versucht im Hintergrund weiter (AutoReconnect)
      }
      break;
    case Mode::Online:
      if (WiFi.status() != WL_CONNECTED) {
        curMode = Mode::Connecting;
        connectStart = millis();
      }
      break;
    case Mode::Fallback:
      if (WiFi.status() == WL_CONNECTED && tState != TestState::Running) {
        stopAp();
        curMode = Mode::Online;
        startMdns();
      }
      break;
    case Mode::Setup:
      break;
  }
}

Mode mode() { return curMode; }
bool apActive() { return apOn; }
String apSsid() { return apName; }
String apPass() { return apPw; }
String staIp() { return WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : String(); }
int rssi() { return WiFi.status() == WL_CONNECTED ? WiFi.RSSI() : 0; }

bool timeValid() {
  time_t t = time(nullptr);
  return t > 1700000000;   // nach NTP-Sync
}

void startTest(const String& ssid, const String& pass) {
  tSsid = ssid;
  tPass = pass;
  tState = TestState::Running;
  tStart = millis();
  WiFi.disconnect(false);
  WiFi.begin(ssid.c_str(), pass.c_str());
}

TestState testState(String& ipOrReason) {
  ipOrReason = tReason;
  return tState;
}
String testedSsid() { return tSsid; }
String testedPass() { return tPass; }

void startScan() {
  if (WiFi.scanComplete() != WIFI_SCAN_RUNNING) WiFi.scanNetworks(true);
}

bool scanResult(String& json) {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_FAILED) WiFi.scanNetworks(true);   // noch nie gestartet oder fehlgeschlagen
  if (n < 0) return false;
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.isEmpty()) continue;
    JsonObject o = arr.add<JsonObject>();
    o["ssid"] = ssid;
    o["rssi"] = WiFi.RSSI(i);
    o["offen"] = WiFi.encryptionType(i) == WIFI_AUTH_OPEN;
  }
  json.clear();
  serializeJson(doc, json);
  return true;
}

}  // namespace net
