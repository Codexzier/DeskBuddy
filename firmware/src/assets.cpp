#include "assets.h"
#include <web_assets_gen.h>

namespace {

bool sameContent(fs::FS& fs, const EmbeddedAsset& a) {
  File f = fs.open(a.path, "r");
  if (!f) return false;
  bool same = f.size() == a.len;
  uint8_t buf[512];
  size_t pos = 0;
  while (same && pos < a.len) {
    size_t n = f.read(buf, min(sizeof(buf), a.len - pos));
    if (n == 0 || memcmp(buf, a.data + pos, n) != 0) same = false;
    pos += n;
  }
  f.close();
  return same;
}

void ensureDir(fs::FS& fs, const String& path) {
  int slash = path.lastIndexOf('/');
  if (slash > 0) fs.mkdir(path.substring(0, slash));
}

void removeTree(fs::FS& fs, const char* dir) {
  File d = fs.open(dir);
  if (!d || !d.isDirectory()) return;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) {
    String p = f.path();
    bool sub = f.isDirectory();
    f.close();
    if (sub) removeTree(fs, p.c_str());
    else fs.remove(p);
  }
  d.close();
  fs.rmdir(dir);
}

}  // namespace

namespace assets {

const EmbeddedAsset* web(const char* path) {
  for (size_t i = 0; i < WEB_ASSET_COUNT; i++) {
    if (strcmp(WEB_ASSETS[i].path, path) == 0) return &WEB_ASSETS[i];
  }
  return nullptr;
}

size_t webCount() { return WEB_ASSET_COUNT; }
const EmbeddedAsset& webAt(size_t i) { return WEB_ASSETS[i]; }

void installFiles(fs::FS& fs) {
  for (size_t i = 0; i < FILE_ASSET_COUNT; i++) {
    const EmbeddedAsset& a = FILE_ASSETS[i];
    if (sameContent(fs, a)) continue;
    ensureDir(fs, a.path);
    File f = fs.open(a.path, "w");
    if (!f || f.write(a.data, a.len) != a.len) log_e("%s konnte nicht geschrieben werden", a.path);
    else log_i("%s aktualisiert", a.path);
    f.close();
  }
  if (fs.exists("/www")) {
    removeTree(fs, "/www");
    log_i("Alte Webseite aus LittleFS entfernt");
  }
}

}  // namespace assets
