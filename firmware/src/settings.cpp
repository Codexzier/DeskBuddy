#include <atomic>
#include "settings.h"
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {
Preferences prefs;
Settings cur;
SemaphoreHandle_t mtx;
std::atomic<uint32_t> rev{1};
const char* NS = "deskbuddy";

const char* ORIENT_NAMES[] = {"hochkant", "quer", "hochkant180", "quer180"};
const char* ORDER_NAMES[]  = {"datum_auf", "datum_ab", "name_auf", "name_ab"};
const char* FIT_NAMES[]    = {"fuellen", "einpassen"};
const char* VIEW_NAMES[]   = {"augen", "bilderrahmen"};

int indexOf(const char* const* names, int n, const char* v) {
  if (!v) return -1;
  for (int i = 0; i < n; i++) if (strcmp(names[i], v) == 0) return i;
  return -1;
}

void save(const Settings& s) {
  prefs.putUChar("ausr", (uint8_t)s.ausrichtung);
  prefs.putUChar("hell", s.helligkeit);
  prefs.putBool("aus_an", s.ausAktiv);
  prefs.putUShort("aus_von", s.ausVon);
  prefs.putUShort("aus_bis", s.ausBis);
  prefs.putUShort("wach_s", s.wachS);
  prefs.putUShort("bild_int", s.intervallS);
  prefs.putUChar("bild_ord", (uint8_t)s.reihenfolge);
  prefs.putUChar("bild_dar", (uint8_t)s.darstellung);
  prefs.putBool("radar_an", s.radar);
  prefs.putBool("radar_spg", s.spiegeln);
  prefs.putUInt("aug_farbe", s.farbe);
  prefs.putUChar("ansicht", (uint8_t)s.ansicht);
  prefs.putString("wet_ort", s.wetterOrt);
  prefs.putFloat("wet_lat", s.wetterLat);
  prefs.putFloat("wet_lon", s.wetterLon);
  prefs.putString("lam_adr", s.lampeAdresse);
  prefs.putUInt("lam_farbe", s.lampeFarbe);
  prefs.putString("lam_ziel", s.lampeZiel);
  prefs.putUChar("mus_vol", s.lautstaerke);
  prefs.putBool("nw_sr", s.spracheAktiv);
  prefs.putString("nw_feed", s.nachrichtenFeed);
}

bool validMac(const String& m) {
  if (m == "all") return true;
  if (m.length() != 17) return false;
  for (int i = 0; i < 17; i++) {
    if (i % 3 == 2) { if (m[i] != ':') return false; }
    else if (!isxdigit((unsigned char)m[i])) return false;
  }
  return true;
}

bool validHostPort(const String& a) {
  if (a.isEmpty()) return true;   // leer = Lampe nicht eingerichtet
  if (a.length() > 64) return false;
  for (char c : a) if (!(isalnum((unsigned char)c) || c == '.' || c == '-' || c == ':')) return false;
  return true;
}

String colorToHex(uint32_t c) {
  char b[8];
  snprintf(b, sizeof b, "#%06lX", (unsigned long)(c & 0xFFFFFF));
  return b;
}

bool parseColor(const char* s, uint32_t& out) {
  if (!s || s[0] != '#' || strlen(s) != 7) return false;
  for (int i = 1; i < 7; i++) if (!isxdigit((unsigned char)s[i])) return false;
  out = strtoul(s + 1, nullptr, 16);
  return true;
}
}  // namespace

namespace settings {

void begin() {
  mtx = xSemaphoreCreateMutex();
  prefs.begin(NS, false);
  Settings d;
  cur.ausrichtung = (Orientation)min<uint8_t>(prefs.getUChar("ausr", (uint8_t)d.ausrichtung), 3);
  cur.helligkeit  = constrain(prefs.getUChar("hell", d.helligkeit), 10, 100);
  cur.ausAktiv    = prefs.getBool("aus_an", d.ausAktiv);
  cur.ausVon      = min<uint16_t>(prefs.getUShort("aus_von", d.ausVon), 1439);
  cur.ausBis      = min<uint16_t>(prefs.getUShort("aus_bis", d.ausBis), 1439);
  cur.wachS       = constrain(prefs.getUShort("wach_s", d.wachS), 30, 1800);
  cur.intervallS  = constrain(prefs.getUShort("bild_int", d.intervallS), 5, 300);
  cur.reihenfolge = (PhotoOrder)min<uint8_t>(prefs.getUChar("bild_ord", (uint8_t)d.reihenfolge), 3);
  cur.darstellung = (PhotoFit)min<uint8_t>(prefs.getUChar("bild_dar", (uint8_t)d.darstellung), 1);
  cur.radar       = prefs.getBool("radar_an", d.radar);
  cur.spiegeln    = prefs.getBool("radar_spg", d.spiegeln);
  cur.farbe       = prefs.getUInt("aug_farbe", d.farbe) & 0xFFFFFF;
  cur.ansicht     = (ViewMode)min<uint8_t>(prefs.getUChar("ansicht", (uint8_t)d.ansicht), 1);
  cur.wetterOrt   = prefs.getString("wet_ort", d.wetterOrt);
  cur.wetterLat   = prefs.getFloat("wet_lat", d.wetterLat);
  cur.wetterLon   = prefs.getFloat("wet_lon", d.wetterLon);
  cur.lampeAdresse= prefs.getString("lam_adr", d.lampeAdresse);
  cur.lampeFarbe  = prefs.getUInt("lam_farbe", d.lampeFarbe) & 0xFFFFFF;
  cur.lampeZiel   = prefs.getString("lam_ziel", d.lampeZiel);
  cur.lautstaerke = min<uint8_t>(prefs.getUChar("mus_vol", d.lautstaerke), 21);
  cur.spracheAktiv = prefs.getBool("nw_sr", d.spracheAktiv);
  cur.nachrichtenFeed = prefs.getString("nw_feed", d.nachrichtenFeed);
}

Settings get() {
  xSemaphoreTake(mtx, portMAX_DELAY);
  Settings s = cur;
  xSemaphoreGive(mtx);
  return s;
}

uint32_t revision() { return rev; }

void toJson(const Settings& s, JsonObject out) {
  JsonObject d = out["display"].to<JsonObject>();
  d["ausrichtung"] = ORIENT_NAMES[(int)s.ausrichtung];
  d["helligkeit"] = s.helligkeit;
  JsonObject b = out["bildschirm"].to<JsonObject>();
  b["aus_aktiv"] = s.ausAktiv;
  b["aus_von"] = minutesToHHMM(s.ausVon);
  b["aus_bis"] = minutesToHHMM(s.ausBis);
  b["wach_s"] = s.wachS;
  JsonObject r = out["bilderrahmen"].to<JsonObject>();
  r["intervall_s"] = s.intervallS;
  r["reihenfolge"] = ORDER_NAMES[(int)s.reihenfolge];
  r["darstellung"] = FIT_NAMES[(int)s.darstellung];
  JsonObject a = out["augen"].to<JsonObject>();
  a["radar"] = s.radar;
  a["spiegeln"] = s.spiegeln;
  a["farbe"] = colorToHex(s.farbe);
  out["ansicht"] = VIEW_NAMES[(int)s.ansicht];
  JsonObject w = out["wetter"].to<JsonObject>();
  w["ort"] = s.wetterOrt;
  w["lat"] = serialized(String(s.wetterLat, 4));
  w["lon"] = serialized(String(s.wetterLon, 4));
  JsonObject l = out["lampe"].to<JsonObject>();
  l["adresse"] = s.lampeAdresse;
  l["farbe"] = colorToHex(s.lampeFarbe);
  l["ziel"] = s.lampeZiel;
  out["musik"]["lautstaerke"] = s.lautstaerke;
  JsonObject n = out["nachrichten"].to<JsonObject>();
  n["sprache"] = s.spracheAktiv;
  n["feed"] = s.nachrichtenFeed;
}

bool applyJson(JsonObjectConst in, JsonObject errors) {
  Settings s = get();
  bool ok = true;
  auto fail = [&](const char* field, const char* msg) { errors[field] = msg; ok = false; };

  if (JsonObjectConst d = in["display"]) {
    if (d["ausrichtung"].is<const char*>()) {
      int i = indexOf(ORIENT_NAMES, 4, d["ausrichtung"]);
      if (i < 0) fail("display.ausrichtung", "hochkant, quer, hochkant180 oder quer180");
      else s.ausrichtung = (Orientation)i;
    }
    if (!d["helligkeit"].isNull()) {
      int v = d["helligkeit"] | -1;
      if (v < 10 || v > 100) fail("display.helligkeit", "10 bis 100");
      else s.helligkeit = v;
    }
  }
  if (JsonObjectConst b = in["bildschirm"]) {
    if (!b["aus_aktiv"].isNull()) s.ausAktiv = b["aus_aktiv"].as<bool>();
    if (!b["aus_von"].isNull() && !parseHHMM(b["aus_von"], s.ausVon)) fail("bildschirm.aus_von", "Uhrzeit hh:mm");
    if (!b["aus_bis"].isNull() && !parseHHMM(b["aus_bis"], s.ausBis)) fail("bildschirm.aus_bis", "Uhrzeit hh:mm");
    if (s.ausVon == s.ausBis) fail("bildschirm.aus_bis", "Von und Bis dürfen nicht gleich sein");
    if (!b["wach_s"].isNull()) {
      int v = b["wach_s"] | -1;
      if (v < 30 || v > 1800) fail("bildschirm.wach_s", "30 bis 1800 Sekunden");
      else s.wachS = v;
    }
  }
  if (JsonObjectConst r = in["bilderrahmen"]) {
    if (!r["intervall_s"].isNull()) {
      int v = r["intervall_s"] | -1;
      if (v < 5 || v > 300) fail("bilderrahmen.intervall_s", "5 bis 300 Sekunden");
      else s.intervallS = v;
    }
    if (r["reihenfolge"].is<const char*>()) {
      int i = indexOf(ORDER_NAMES, 4, r["reihenfolge"]);
      if (i < 0) fail("bilderrahmen.reihenfolge", "datum_auf, datum_ab, name_auf oder name_ab");
      else s.reihenfolge = (PhotoOrder)i;
    }
    if (r["darstellung"].is<const char*>()) {
      int i = indexOf(FIT_NAMES, 2, r["darstellung"]);
      if (i < 0) fail("bilderrahmen.darstellung", "fuellen oder einpassen");
      else s.darstellung = (PhotoFit)i;
    }
  }
  if (JsonObjectConst a = in["augen"]) {
    if (!a["radar"].isNull()) s.radar = a["radar"].as<bool>();
    if (!a["spiegeln"].isNull()) s.spiegeln = a["spiegeln"].as<bool>();
    if (!a["farbe"].isNull() && !parseColor(a["farbe"], s.farbe)) fail("augen.farbe", "Farbe #RRGGBB");
  }
  if (JsonObjectConst w = in["wetter"]) {
    if (!w["ort"].isNull()) {
      String o = w["ort"] | "";
      if (o.isEmpty() || o.length() > 40) fail("wetter.ort", "1 bis 40 Zeichen");
      else s.wetterOrt = o;
    }
    if (!w["lat"].isNull()) {
      float v = w["lat"] | 999.0f;
      if (v < -90 || v > 90) fail("wetter.lat", "-90 bis 90");
      else s.wetterLat = v;
    }
    if (!w["lon"].isNull()) {
      float v = w["lon"] | 999.0f;
      if (v < -180 || v > 180) fail("wetter.lon", "-180 bis 180");
      else s.wetterLon = v;
    }
  }
  if (JsonObjectConst l = in["lampe"]) {
    if (!l["adresse"].isNull()) {
      String a = l["adresse"] | "";
      a.trim();
      if (!validHostPort(a)) fail("lampe.adresse", "Adresse wie 192.168.178.20:8088");
      else s.lampeAdresse = a;
    }
    if (!l["farbe"].isNull() && !parseColor(l["farbe"], s.lampeFarbe)) fail("lampe.farbe", "Farbe #RRGGBB");
    if (!l["ziel"].isNull()) {
      String z = l["ziel"] | "";
      z.toUpperCase();
      if (z == "ALL") z = "all";
      if (!validMac(z)) fail("lampe.ziel", "all oder MAC wie AA:BB:CC:DD:EE:FF");
      else s.lampeZiel = z;
    }
  }
  if (JsonObjectConst m = in["musik"]) {
    if (!m["lautstaerke"].isNull()) {
      int v = m["lautstaerke"] | -1;
      if (v < 0 || v > 21) fail("musik.lautstaerke", "0 bis 21");
      else s.lautstaerke = v;
    }
  }
  if (JsonObjectConst n = in["nachrichten"]) {
    if (!n["sprache"].isNull()) s.spracheAktiv = n["sprache"].as<bool>();
    if (!n["feed"].isNull()) {
      String f = n["feed"] | "";
      f.trim();
      bool scheme = f.startsWith("https://") || f.startsWith("http://");
      bool clean = true;
      for (size_t i = 0; i < f.length(); i++) if ((uint8_t)f[i] <= ' ' || f[i] == '"') clean = false;
      if (!scheme || !clean || f.length() < 12 || f.length() > 200) fail("nachrichten.feed", "Adresse eines Podcast-Feeds (https://…, bis 200 Zeichen)");
      else s.nachrichtenFeed = f;
    }
  }
  if (in["ansicht"].is<const char*>()) {
    int i = indexOf(VIEW_NAMES, 2, in["ansicht"]);
    if (i < 0) fail("ansicht", "augen oder bilderrahmen");
    else s.ansicht = (ViewMode)i;
  }
  if (!ok) return false;

  xSemaphoreTake(mtx, portMAX_DELAY);
  cur = s;
  save(cur);
  rev++;
  xSemaphoreGive(mtx);
  return true;
}

void setView(ViewMode v) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  if (cur.ansicht != v) {
    cur.ansicht = v;
    prefs.putUChar("ansicht", (uint8_t)v);
    rev++;
  }
  xSemaphoreGive(mtx);
}

void setVolume(uint8_t v) {
  v = min<uint8_t>(v, 21);
  xSemaphoreTake(mtx, portMAX_DELAY);
  if (cur.lautstaerke != v) {
    cur.lautstaerke = v;
    prefs.putUChar("mus_vol", v);
    rev++;
  }
  xSemaphoreGive(mtx);
}

bool hasWifi() { return prefs.isKey("wlan_ssid") && prefs.getString("wlan_ssid").length() > 0; }
String wifiSsid() { return prefs.getString("wlan_ssid", ""); }
String wifiPass() { return prefs.getString("wlan_pw", ""); }

void saveWifi(const String& ssid, const String& pass) {
  prefs.putString("wlan_ssid", ssid);
  prefs.putString("wlan_pw", pass);
}

bool forceSetup() { return prefs.getBool("setup_neu", false); }
void setForceSetup(bool on) { prefs.putBool("setup_neu", on); }

void factoryReset() {
  xSemaphoreTake(mtx, portMAX_DELAY);
  prefs.clear();
  cur = Settings();
  rev++;
  xSemaphoreGive(mtx);
}

String minutesToHHMM(uint16_t m) {
  char b[6];
  snprintf(b, sizeof b, "%02u:%02u", m / 60, m % 60);
  return b;
}

bool parseHHMM(const char* s, uint16_t& out) {
  if (!s) return false;
  int h, m;
  char extra;
  if (sscanf(s, "%d:%d%c", &h, &m, &extra) != 2) return false;
  if (h < 0 || h > 23 || m < 0 || m > 59) return false;
  out = h * 60 + m;
  return true;
}

}  // namespace settings
