#include "news.h"
#include "config.h"
#include "settings.h"
#include "music.h"
#include "ui.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <NetworkClientSecure.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {
using news::State;
SemaphoreHandle_t mtx;
TaskHandle_t taskHandle = nullptr;
std::atomic<State> cur{State::Bereit};
String curTitle, curError;
uint32_t errorAt = 0;

void set(State s, const String& title, const String& err) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  if (title.length()) curTitle = title;
  curError = err;
  xSemaphoreGive(mtx);
  if (s == State::Fehler) errorAt = millis();
  cur = s;
}

// Display-Schrift kennt keine Umlaute
String ascii(const String& in) {
  String o;
  for (size_t i = 0; i < in.length(); i++) {
    uint8_t c = in[i];
    if (c < 0x80) { o += (char)c; continue; }
    if (c == 0xC3 && i + 1 < in.length()) {
      uint8_t d = in[++i];
      switch (d) {
        case 0xA4: o += "ae"; break; case 0xB6: o += "oe"; break; case 0xBC: o += "ue"; break;
        case 0x84: o += "Ae"; break; case 0x96: o += "Oe"; break; case 0x9C: o += "Ue"; break;
        case 0x9F: o += "ss"; break; default: o += '?';
      }
      continue;
    }
    while (i + 1 < in.length() && ((uint8_t)in[i + 1] & 0xC0) == 0x80) i++;   // restliche UTF-8-Bytes
    o += '?';
  }
  return o;
}

void fail(const String& msg) {
  log_w("Nachrichten: %s", msg.c_str());
  set(State::Fehler, "", msg);
  ui::showMessage("Nachrichten", ascii(msg), 4000);
  music::playSound(SOUND_ERROR);
}

String decodeXml(String s) {
  s.replace("&amp;", "&");
  s.replace("&lt;", "<");
  s.replace("&gt;", ">");
  s.replace("&quot;", "\"");
  s.replace("&apos;", "'");
  s.replace("&#38;", "&");
  return s;
}

String stripCdata(String s) {
  s.trim();
  if (s.startsWith("<![CDATA[") && s.endsWith("]]>")) s = s.substring(9, s.length() - 3);
  return decodeXml(s);
}

// Liest den Feed als Strom und hört bei der ersten <enclosure> des ersten <item> auf (Feeds sind oft
// mehrere 100 KB groß). Liefert URL der MP3 und Titel der Folge.
bool readFeed(const String& feed, String& mp3, String& title, String& err) {
  NetworkClientSecure tls;
  NetworkClient plain;
  tls.setInsecure();   // öffentlicher Feed, keine Zugangsdaten; spart das Zertifikatsbündel im Flash
  HTTPClient http;
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setTimeout(8000);
  http.setConnectTimeout(8000);
  http.setUserAgent("DeskBuddy/0.1");
  http.useHTTP10(true);   // keine Chunked-Übertragung: der Strom wird direkt gelesen
  bool ok = feed.startsWith("https://") ? http.begin(tls, feed) : http.begin(plain, feed);
  if (!ok) { err = "Feed-Adresse ungültig"; return false; }
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    err = code < 0 ? "Feed nicht erreichbar" : "Feed antwortet mit HTTP " + String(code);
    http.end();
    return false;
  }
  NetworkClient* s = http.getStreamPtr();
  String buf;
  buf.reserve(4096);
  size_t total = 0;
  int itemAt = -1;
  uint32_t lastData = millis();
  uint8_t chunk[512];
  while (total < NEWS_FEED_MAX_SCAN && (http.connected() || s->available())) {
    int n = s->available();
    if (n <= 0) {
      if (millis() - lastData > 8000) break;
      delay(10);
      continue;
    }
    n = s->readBytes(chunk, min(n, (int)sizeof chunk));
    if (n <= 0) continue;
    lastData = millis();
    total += n;
    buf.concat((const char*)chunk, n);
    if (itemAt < 0) {
      itemAt = buf.indexOf("<item");
      if (itemAt < 0) {
        if (buf.length() > 2048) buf.remove(0, buf.length() - 64);   // Kopf des Feeds verwerfen
        continue;
      }
      buf.remove(0, itemAt);
      itemAt = 0;
    }
    if (title.isEmpty()) {
      int a = buf.indexOf("<title>"), b = buf.indexOf("</title>");
      if (a >= 0 && b > a) title = stripCdata(buf.substring(a + 7, b));
    }
    int e = buf.indexOf("<enclosure");
    if (e >= 0) {
      int end = buf.indexOf('>', e);
      if (end < 0) continue;   // Tag noch nicht vollständig
      String tag = buf.substring(e, end);
      int u = tag.indexOf("url=\"");
      int q = u >= 0 ? tag.indexOf('"', u + 5) : -1;
      if (u < 0 || q < 0) {
        u = tag.indexOf("url='");
        q = u >= 0 ? tag.indexOf('\'', u + 5) : -1;
      }
      if (u >= 0 && q > u) mp3 = decodeXml(tag.substring(u + 5, q));
      break;
    }
    if (buf.length() > 8192) buf.remove(0, buf.length() - 1024);   // Beschreibung ohne Treffer kürzen
  }
  http.end();
  if (mp3.isEmpty()) {
    err = "Keine Folge im Feed gefunden";
    return false;
  }
  return true;
}

void task(void*) {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (WiFi.status() != WL_CONNECTED) {
      fail("Kein WLAN");
      continue;
    }
    set(State::Laedt, "", "");
    String feed = settings::get().nachrichtenFeed, mp3, title, err;
    if (!readFeed(feed, mp3, title, err)) {
      fail(err);
      continue;
    }
    if (title.isEmpty()) title = "Nachrichten";
    log_i("Nachrichten: %s -> %s", title.c_str(), mp3.c_str());
    set(State::Laedt, title, "");
    music::playStream(mp3, title);
  }
}
}  // namespace

namespace news {

void begin() {
  mtx = xSemaphoreCreateMutex();
  // TLS-Handshake und Feed-Parser brauchen etwas Stack
  xTaskCreatePinnedToCore(task, "nachrichten", 8192, nullptr, 2, &taskHandle, 0);
}

void request() {
  if (!taskHandle || cur == State::Laedt) return;
  xTaskNotifyGive(taskHandle);
}

void stop() {
  if (active()) music::stop();
}

bool active() {
  State s = cur;
  return s == State::Laedt || s == State::Spielt;
}

State state() { return cur; }

String title() {
  xSemaphoreTake(mtx, portMAX_DELAY);
  String t = curTitle;
  xSemaphoreGive(mtx);
  return t;
}

void onStarted() {
  cur = State::Spielt;
}

void onEnded(bool failed) {
  if (failed) fail("Folge nicht abspielbar");
  else if (active()) cur = State::Bereit;
}

void toJson(JsonObject out) {
  static const char* NAMES[] = {"bereit", "laedt", "spielt", "fehler"};
  xSemaphoreTake(mtx, portMAX_DELAY);
  State s = cur;
  if (s == State::Fehler && millis() - errorAt > 60000) s = State::Bereit;   // Fehler nach 1 min ausblenden
  out["status"] = NAMES[(int)s];
  out["titel"] = curTitle;
  out["fehler"] = s == State::Fehler ? curError : "";
  xSemaphoreGive(mtx);
  out["feed"] = settings::get().nachrichtenFeed;
}

}  // namespace news
