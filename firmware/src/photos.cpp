#include <atomic>
#include "photos.h"
#include "config.h"
#include <SD_MMC.h>
#include <LittleFS.h>
#include <algorithm>
#include <time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {
bool sd = false;
fs::FS* store = &LittleFS;
std::vector<photos::Photo> items;
uint32_t nextId = 1;
std::atomic<uint32_t> rev{1};
SemaphoreHandle_t mtx;
const char* INDEX = PHOTO_DIR "/index.json";

void saveIndex() {
  JsonDocument doc;
  JsonArray arr = doc["bilder"].to<JsonArray>();
  for (auto& p : items) {
    JsonObject o = arr.add<JsonObject>();
    o["id"] = p.id;
    o["name"] = p.name;
    o["aufgenommen"] = p.aufgenommen;
    o["hochgeladen"] = p.hochgeladen;
    o["kb"] = p.kb;
  }
  doc["next_id"] = nextId;
  File f = store->open(PHOTO_DIR "/index.tmp", FILE_WRITE);
  if (!f) return;
  serializeJson(doc, f);
  f.close();
  store->remove(INDEX);
  store->rename(PHOTO_DIR "/index.tmp", INDEX);
}

void loadIndex() {
  items.clear();
  File f = store->open(INDEX, FILE_READ);
  if (!f) return;
  JsonDocument doc;
  if (deserializeJson(doc, f)) { f.close(); return; }
  f.close();
  for (JsonObject o : doc["bilder"].as<JsonArray>()) {
    photos::Photo p;
    p.id = o["id"] | 0;
    p.name = o["name"] | "";
    p.aufgenommen = o["aufgenommen"] | "";
    p.hochgeladen = o["hochgeladen"] | "";
    p.kb = o["kb"] | 0;
    if (p.id) items.push_back(p);
  }
  nextId = doc["next_id"] | 1;
  for (auto& p : items) nextId = max(nextId, p.id + 1);
}

// Liest Breite/Höhe aus dem JPEG-Kopf. progressive = true bei SOF2 (vom Decoder nicht unterstützt).
bool jpegInfo(File& f, uint16_t& w, uint16_t& h, bool& progressive) {
  progressive = false;
  uint8_t b[2];
  if (f.read(b, 2) != 2 || b[0] != 0xFF || b[1] != 0xD8) return false;
  while (f.available()) {
    int c = f.read();
    if (c != 0xFF) continue;
    int marker = f.read();
    while (marker == 0xFF) marker = f.read();
    if (marker < 0) return false;
    if (marker == 0xD8 || (marker >= 0xD0 && marker <= 0xD7) || marker == 0x01) continue;
    uint8_t lenb[2];
    if (f.read(lenb, 2) != 2) return false;
    uint16_t len = (lenb[0] << 8) | lenb[1];
    if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
      uint8_t s[5];
      if (f.read(s, 5) != 5) return false;
      h = (s[1] << 8) | s[2];
      w = (s[3] << 8) | s[4];
      progressive = marker == 0xC2;
      return true;
    }
    if (len < 2) return false;
    f.seek(f.position() + len - 2);
  }
  return false;
}

bool checkPart(const String& path, bool quer, String& err, size_t& size) {
  File f = store->open(path, FILE_READ);
  if (!f) { err = quer ? "Querformat fehlt" : "Hochformat fehlt"; return false; }
  size = f.size();
  if (size == 0 || size > PHOTO_MAX_BYTES) { f.close(); err = "Datei größer als 200 KB"; return false; }
  uint16_t w = 0, h = 0;
  bool prog;
  bool ok = jpegInfo(f, w, h, prog);
  f.close();
  if (!ok) { err = "Kein gültiges JPEG"; return false; }
  if (prog) { err = "Progressives JPEG wird nicht unterstützt"; return false; }
  uint16_t ew = quer ? 320 : 240, eh = quer ? 240 : 320;
  if (w != ew || h != eh) { err = String("Maße müssen ") + ew + " × " + eh + " sein"; return false; }
  return true;
}

String nowIso() {
  time_t t = time(nullptr);
  if (t < 1700000000) return "";
  struct tm tmv;
  localtime_r(&t, &tmv);
  char b[24];
  strftime(b, sizeof b, "%Y-%m-%dT%H:%M:%S", &tmv);
  return b;
}
}  // namespace

namespace photos {

void begin() {
  mtx = xSemaphoreCreateMutex();
  SD_MMC.setPins(PIN_SD_CLK, PIN_SD_CMD, PIN_SD_D0, PIN_SD_D1, PIN_SD_D2, PIN_SD_D3);
  if (SD_MMC.begin("/sdcard", false) && SD_MMC.cardType() != CARD_NONE) {
    sd = true;
    store = &SD_MMC;
    log_i("Bilder auf microSD");
  } else {
    sd = false;
    store = &LittleFS;
    log_i("Keine microSD, Bilder auf LittleFS");
  }
  if (!store->exists(PHOTO_DIR)) store->mkdir(PHOTO_DIR);
  lock();
  loadIndex();
  unlock();
}

bool onSd() { return sd; }
fs::FS& fs() { return *store; }
uint64_t totalBytes() { return sd ? SD_MMC.totalBytes() : LittleFS.totalBytes(); }
uint64_t usedBytes() { return sd ? SD_MMC.usedBytes() : LittleFS.usedBytes(); }
size_t count() { return items.size(); }
uint32_t revision() { return rev; }
void lock() { xSemaphoreTake(mtx, portMAX_DELAY); }
void unlock() { xSemaphoreGive(mtx); }

String fileName(uint32_t id, bool quer) {
  char b[16];
  snprintf(b, sizeof b, "%04lu_%c.jpg", (unsigned long)id, quer ? 'q' : 'h');
  return b;
}
String path(uint32_t id, bool quer) { return String(PHOTO_DIR "/") + fileName(id, quer); }

static std::vector<Photo> sortedCopy(PhotoOrder order) {
  std::vector<Photo> v = items;
  auto byDate = [](const Photo& a, const Photo& b) {
    return a.aufgenommen == b.aufgenommen ? a.id < b.id : a.aufgenommen < b.aufgenommen;
  };
  auto byName = [](const Photo& a, const Photo& b) {
    int c = strcasecmp(a.name.c_str(), b.name.c_str());
    return c == 0 ? a.id < b.id : c < 0;
  };
  switch (order) {
    case PhotoOrder::DatumAuf: std::sort(v.begin(), v.end(), byDate); break;
    case PhotoOrder::DatumAb:  std::sort(v.begin(), v.end(), byDate); std::reverse(v.begin(), v.end()); break;
    case PhotoOrder::NameAuf:  std::sort(v.begin(), v.end(), byName); break;
    case PhotoOrder::NameAb:   std::sort(v.begin(), v.end(), byName); std::reverse(v.begin(), v.end()); break;
  }
  return v;
}

void listJson(PhotoOrder order, JsonArray out) {
  lock();
  auto v = sortedCopy(order);
  unlock();
  for (auto& p : v) {
    JsonObject o = out.add<JsonObject>();
    o["id"] = p.id;
    o["name"] = p.name;
    o["aufgenommen"] = p.aufgenommen;
    o["hochgeladen"] = p.hochgeladen;
    o["kb"] = p.kb;
    o["hoch"] = fileName(p.id, false);
    o["quer"] = fileName(p.id, true);
  }
}

std::vector<uint32_t> orderedIds(PhotoOrder order) {
  lock();
  auto v = sortedCopy(order);
  unlock();
  std::vector<uint32_t> ids;
  for (auto& p : v) ids.push_back(p.id);
  return ids;
}

String tempPath(uint32_t uploadId, bool quer) {
  char b[40];
  snprintf(b, sizeof b, PHOTO_DIR "/up_%08lx_%c.tmp", (unsigned long)uploadId, quer ? 'q' : 'h');
  return b;
}

bool commitUpload(uint32_t uploadId, const String& name, const String& aufgenommen, String& err, uint32_t& newId) {
  String th = tempPath(uploadId, false), tq = tempPath(uploadId, true);
  size_t sh = 0, sq = 0;
  lock();
  bool ok = checkPart(th, false, err, sh) && checkPart(tq, true, err, sq);
  if (ok) {
    newId = nextId++;
    store->remove(path(newId, false));
    store->remove(path(newId, true));
    ok = store->rename(th, path(newId, false)) && store->rename(tq, path(newId, true));
    if (!ok) err = "Speichern fehlgeschlagen";
  }
  if (ok) {
    Photo p;
    p.id = newId;
    p.name = name.length() ? name.substring(0, 120) : fileName(newId, false);
    p.aufgenommen = aufgenommen.substring(0, 19);
    p.hochgeladen = nowIso();
    if (p.aufgenommen.isEmpty()) p.aufgenommen = p.hochgeladen;
    p.kb = (sh + sq + 1023) / 1024;
    items.push_back(p);
    saveIndex();
    rev++;
  }
  store->remove(th);
  store->remove(tq);
  unlock();
  return ok;
}

void discardUpload(uint32_t uploadId) {
  lock();
  store->remove(tempPath(uploadId, false));
  store->remove(tempPath(uploadId, true));
  unlock();
}

bool exists(uint32_t id) {
  lock();
  bool f = std::any_of(items.begin(), items.end(), [&](const Photo& p) { return p.id == id; });
  unlock();
  return f;
}

bool remove(uint32_t id) {
  lock();
  auto it = std::find_if(items.begin(), items.end(), [&](const Photo& p) { return p.id == id; });
  bool found = it != items.end();
  if (found) {
    items.erase(it);
    store->remove(path(id, false));
    store->remove(path(id, true));
    saveIndex();
    rev++;
  }
  unlock();
  return found;
}

}  // namespace photos
