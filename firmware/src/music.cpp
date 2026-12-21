#include "music.h"
#include "config.h"
#include "settings.h"
#include "photos.h"
#include "codec.h"
#include <Audio.h>
#include <algorithm>
#include <vector>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>

namespace {
enum class Cmd : uint8_t { Play, Toggle, Next, Prev, Stop, Rescan };
struct Msg {
  Cmd cmd;
  int arg;
};

Audio* audio = nullptr;
QueueHandle_t queue;
SemaphoreHandle_t mtx;
struct TrackInfo { String name; uint32_t kb; };
std::vector<TrackInfo> trackInfo;
int current = -1;
bool isPlaying = false;
bool isPaused = false;
bool available = false;
volatile bool eof = false;
uint32_t posS = 0, durS = 0;

void amp(bool on) { digitalWrite(PIN_AMP_EN, on ? LOW : HIGH); }

void scan() {
  std::vector<TrackInfo> list;
  fs::FS& fs = photos::fs();
  if (!fs.exists(MUSIC_DIR)) fs.mkdir(MUSIC_DIR);
  File d = fs.open(MUSIC_DIR);
  if (d) {
    for (File f = d.openNextFile(); f; f = d.openNextFile()) {
      String n = f.name();
      int slash = n.lastIndexOf('/');
      if (slash >= 0) n = n.substring(slash + 1);
      String low = n;
      low.toLowerCase();
      if (!f.isDirectory() && low.endsWith(".mp3")) list.push_back({n, (uint32_t)((f.size() + 1023) / 1024)});
      f.close();
    }
    d.close();
  }
  std::sort(list.begin(), list.end(),
            [](const TrackInfo& a, const TrackInfo& b) { return strcasecmp(a.name.c_str(), b.name.c_str()) < 0; });
  xSemaphoreTake(mtx, portMAX_DELAY);
  String cur = (current >= 0 && current < (int)trackInfo.size()) ? trackInfo[current].name : "";
  trackInfo = list;
  current = -1;
  for (size_t i = 0; i < list.size(); i++) if (list[i].name == cur) current = i;
  xSemaphoreGive(mtx);
}

void startTrack(int idx) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  int n = trackInfo.size();
  if (n == 0) { xSemaphoreGive(mtx); return; }
  idx = (idx % n + n) % n;
  String path = String(MUSIC_DIR "/") + trackInfo[idx].name;
  current = idx;
  xSemaphoreGive(mtx);
  amp(true);
  bool ok = audio->connecttoFS(photos::fs(), path.c_str());
  xSemaphoreTake(mtx, portMAX_DELAY);
  isPlaying = ok;
  isPaused = false;
  xSemaphoreGive(mtx);
  if (!ok) { amp(false); log_w("Titel %s nicht abspielbar", path.c_str()); }
}

void stopPlayback() {
  audio->stopSong();
  amp(false);
  xSemaphoreTake(mtx, portMAX_DELAY);
  isPlaying = false;
  isPaused = false;
  xSemaphoreGive(mtx);
}

void task(void*) {
  uint32_t volRev = 0;
  for (;;) {
    Msg m;
    while (xQueueReceive(queue, &m, 0) == pdTRUE) {
      switch (m.cmd) {
        case Cmd::Play: startTrack(m.arg); break;
        case Cmd::Next: startTrack(current + 1); break;
        case Cmd::Prev:
          // wie üblich: nach 3 s zum Titelanfang, sonst vorheriger Titel
          if (isPlaying && audio->getAudioCurrentTime() > 3) startTrack(current);
          else startTrack(current - 1);
          break;
        case Cmd::Toggle:
          if (!isPlaying) startTrack(current < 0 ? 0 : current);
          else {
            audio->pauseResume();
            xSemaphoreTake(mtx, portMAX_DELAY);
            isPaused = !isPaused;
            xSemaphoreGive(mtx);
            amp(!isPaused);
          }
          break;
        case Cmd::Stop: stopPlayback(); break;
        case Cmd::Rescan: scan(); break;
      }
    }
    if (settings::revision() != volRev) {
      volRev = settings::revision();
      audio->setVolume(settings::get().lautstaerke);
    }
    if (eof) {
      eof = false;
      startTrack(current + 1);   // Wiedergabeliste weiter, am Ende von vorn
    }
    audio->loop();
    if (isPlaying) {
      posS = audio->getAudioCurrentTime();
      durS = audio->getAudioFileDuration();
    }
    vTaskDelay(1);
  }
}

void send(Cmd c, int arg = 0) {
  if (!queue) return;
  Msg m{c, arg};
  xQueueSend(queue, &m, 0);
}
}  // namespace

namespace music {

void begin() {
  mtx = xSemaphoreCreateMutex();
  queue = xQueueCreate(8, sizeof(Msg));
  amp(false);

  // Der Player gibt MCLK = 256 × Abtastrate aus; der Codec ist auf dieses Verhältnis eingestellt.
  available = codec::begin();
  audio = new Audio(I2S_NUM_0);
  if (!audio->setPinout(PIN_I2S_BCLK, PIN_I2S_WS, PIN_I2S_DOUT, PIN_I2S_MCLK)) log_e("I2S-Ausgang nicht gestartet");
  audio->setVolume(settings::get().lautstaerke);
  Audio::audio_info_callback = [](Audio::msg_t m) {
    if (m.e == Audio::evt_eof) eof = true;
  };
  scan();
  xTaskCreatePinnedToCore(task, "musik", 8192, nullptr, 4, nullptr, 0);
}

void prev() { send(Cmd::Prev); }
void togglePlay() { send(Cmd::Toggle); }
void next() { send(Cmd::Next); }
void play(int index) { send(Cmd::Play, index); }
void stop() { send(Cmd::Stop); }
void rescan() { send(Cmd::Rescan); }
const char* dir() { return MUSIC_DIR; }

bool playing() { return isPlaying && !isPaused; }

String title() {
  xSemaphoreTake(mtx, portMAX_DELAY);
  String t = (current >= 0 && current < (int)trackInfo.size()) ? trackInfo[current].name : "";
  xSemaphoreGive(mtx);
  return t;
}

void toJson(JsonObject out) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  out["codec"] = available;
  out["spielt"] = isPlaying && !isPaused;
  out["pausiert"] = isPlaying && isPaused;
  out["index"] = current;
  out["titel"] = (current >= 0 && current < (int)trackInfo.size()) ? trackInfo[current].name : "";
  out["position_s"] = isPlaying ? posS : 0;
  out["dauer_s"] = isPlaying ? durS : 0;
  out["lautstaerke"] = settings::get().lautstaerke;
  out["ordner"] = MUSIC_DIR;
  JsonArray arr = out["titelliste"].to<JsonArray>();
  for (auto& t : trackInfo) {
    JsonObject o = arr.add<JsonObject>();
    o["name"] = t.name;
    o["kb"] = t.kb;
  }
  xSemaphoreGive(mtx);
}

}  // namespace music
