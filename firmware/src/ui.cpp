#include "ui.h"
#include "config.h"
#include "settings.h"
#include "net.h"
#include "auth.h"
#include "photos.h"
#include "radar.h"
#include "music.h"
#include "eyes.h"
#include "weather.h"
#include "voice.h"
#include "news.h"
#include <FS.h>
#include <LovyanGFX.hpp>
#include <time.h>
#include <math.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {

// ---------------------------------------------------------------------------------------------
// LovyanGFX-Konfiguration für das Freenove FNK0104B (ILI9341V + FT6336G)
class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 panel;
  lgfx::Bus_SPI bus;
  lgfx::Light_PWM light;
  lgfx::Touch_FT5x06 touch;   // FT6336G ist kompatibel

 public:
  LGFX() {
    {
      auto c = bus.config();
      c.spi_host = SPI2_HOST;
      c.spi_mode = 0;
      c.freq_write = 40000000;
      c.freq_read = 16000000;
      c.spi_3wire = false;
      c.use_lock = true;
      c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = PIN_TFT_SCK;
      c.pin_mosi = PIN_TFT_MOSI;
      c.pin_miso = PIN_TFT_MISO;
      c.pin_dc = PIN_TFT_DC;
      bus.config(c);
      panel.setBus(&bus);
    }
    {
      auto c = panel.config();
      c.pin_cs = PIN_TFT_CS;
      c.pin_rst = -1;   // Reset hängt an CHIP_PU
      c.pin_busy = -1;
      c.panel_width = 240;
      c.panel_height = 320;
      c.offset_rotation = 0;
      c.readable = true;
      c.invert = TFT_INVERT;
      c.rgb_order = false;
      c.bus_shared = false;
      panel.config(c);
    }
    {
      auto c = light.config();
      c.pin_bl = PIN_TFT_BL;
      c.invert = false;
      c.freq = 12000;
      c.pwm_channel = 7;
      light.config(c);
      panel.setLight(&light);
    }
    {
      auto c = touch.config();
      c.x_min = 0;
      c.x_max = 239;
      c.y_min = 0;
      c.y_max = 319;
      c.pin_int = PIN_TOUCH_INT;
      c.pin_rst = PIN_TOUCH_RST;
      c.bus_shared = false;
      c.offset_rotation = 0;
      // Hinweis: Bus 0 auf 16/15 teilt sich der Touch später mit dem Audio-Codec ES8311.
      c.i2c_port = 0;
      c.i2c_addr = 0x38;
      c.pin_sda = PIN_I2C_SDA;
      c.pin_scl = PIN_I2C_SCL;
      c.freq = 400000;
      touch.config(c);
      panel.setTouch(&touch);
    }
    setPanel(&panel);
  }
};

LGFX lcd;
LGFX_Sprite center(&lcd);
Eyes eyes;

SemaphoreHandle_t msgMtx;
volatile bool resetConfirmRequested = false;
String msgTitle, msgLine;
uint32_t msgUntil = 0;
volatile bool msgDirty = false;

// Layout
int W = 240, H = 320, STATUS_H = 24, MUSIC_H = 48, CENTER_Y = 24, CENTER_H = 248;
bool quer = false;

// Zustand
enum class Screen { None, Setup, Message, ResetConfirm, Normal };
Screen shown = Screen::None;
uint32_t settingsRev = 0;
Settings cfg;
bool screenOn = true;
uint32_t wakeUntil = 0;
uint32_t resetConfirmUntil = 0;
uint32_t infoUntil = 0;      // Adresse einblenden
uint32_t barsUntil = 0;      // Leisten über dem Foto
uint32_t toastUntil = 0;     // „Falsche PIN“
bool barsVisible = true;
bool needFull = true;
uint32_t lastStatusDraw = 0;
String lastStatusKey;
bool lastPlaying = false;

// Bilderrahmen
std::vector<uint32_t> photoIds;
uint32_t photoRev = 0, photoSettingsRev = 0;
int photoIdx = -1;
uint32_t nextPhotoMs = 0;
bool photoDrawn = false;
bool photoNeedsDraw = false;

// Touch
bool touching = false;
bool touchSwallow = false;
int tx0 = 0, ty0 = 0, txLast = 0, tyLast = 0;

// Radar-Ziel (mit Hysterese)
bool hasTrack = false;
float trackX = 0, trackY = 0;

// Schriften nur ASCII (DejaVu): Texte am Display ohne Umlaute
const lgfx::IFont* FONT_S = &fonts::DejaVu12;
const lgfx::IFont* FONT_M = &fonts::DejaVu18;
const lgfx::IFont* FONT_L = &fonts::DejaVu24;

uint16_t rgb(uint32_t c) { return lcd.color565((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF); }

void applyLayout() {
  lcd.setRotation((uint8_t)cfg.ausrichtung);
  W = lcd.width();
  H = lcd.height();
  quer = W > H;
  STATUS_H = 24;
  MUSIC_H = quer ? 40 : 48;
  CENTER_Y = STATUS_H;
  CENTER_H = H - STATUS_H - MUSIC_H;
  if (center.width() != W || center.height() != CENTER_H) {
    center.deleteSprite();
    center.setPsram(true);
    center.setColorDepth(16);
    center.createSprite(W, CENTER_H);
  }
  needFull = true;
  photoRev = 0;   // Bildliste neu (andere Fassung)
}

bool inOffWindow() {
  if (!cfg.ausAktiv || !net::timeValid()) return false;
  time_t t = time(nullptr);
  struct tm tmv;
  localtime_r(&t, &tmv);
  uint16_t m = tmv.tm_hour * 60 + tmv.tm_min;
  if (cfg.ausVon < cfg.ausBis) return m >= cfg.ausVon && m < cfg.ausBis;
  return m >= cfg.ausVon || m < cfg.ausBis;   // über Mitternacht
}

void setBacklight(bool on) {
  lcd.setBrightness(on ? (uint8_t)(cfg.helligkeit * 255 / 100) : 0);
}

// ---------------------------------------------------------------------------------------------
// Zeichnen

void drawWifiIcon(int x, int y, int rssi, bool ok) {
  int level = !ok ? 0 : rssi > -55 ? 4 : rssi > -65 ? 3 : rssi > -75 ? 2 : 1;
  for (int i = 0; i < 4; i++) {
    int bh = 4 + i * 4;
    lcd.fillRect(x + i * 5, y + 16 - bh, 4, bh, i < level ? TFT_WHITE : 0x4208);
  }
  if (!ok) {
    lcd.drawLine(x, y, x + 18, y + 16, TFT_RED);
    lcd.drawLine(x, y + 16, x + 18, y, TFT_RED);
  }
}

String timeText() {
  if (!net::timeValid()) return "--:--";
  time_t t = time(nullptr);
  struct tm tmv;
  localtime_r(&t, &tmv);
  char b[6];
  strftime(b, sizeof b, "%H:%M", &tmv);
  return b;
}

// kleines Wettersymbol (16 × 16) aus Grundformen, Mitte bei (cx, cy)
void drawWeatherIcon(int cx, int cy, weather::Icon ic, bool day) {
  const uint16_t SUN = TFT_YELLOW, CLOUD = 0xC618, DARK = 0x8410, RAIN = 0x5D9F, MOON = 0xFFF4;
  auto cloud = [&](int x, int y, uint16_t c) {
    lcd.fillCircle(x - 3, y + 1, 4, c);
    lcd.fillCircle(x + 2, y - 1, 5, c);
    lcd.fillRoundRect(x - 7, y + 1, 15, 5, 2, c);
  };
  switch (ic) {
    case weather::Icon::Sun:
      if (day) {
        lcd.fillCircle(cx, cy, 4, SUN);
        for (int a = 0; a < 8; a++) {
          float r = a * (float)M_PI / 4;
          lcd.drawLine(cx + cosf(r) * 6, cy + sinf(r) * 6, cx + cosf(r) * 8, cy + sinf(r) * 8, SUN);
        }
      } else {
        lcd.fillCircle(cx, cy, 6, MOON);
        lcd.fillCircle(cx + 3, cy - 2, 5, 0x18E3);
      }
      break;
    case weather::Icon::PartCloud:
      if (day) lcd.fillCircle(cx - 3, cy - 3, 4, SUN);
      else lcd.fillCircle(cx - 3, cy - 3, 4, MOON);
      cloud(cx + 1, cy + 1, CLOUD);
      break;
    case weather::Icon::Cloud: cloud(cx, cy, CLOUD); break;
    case weather::Icon::Fog:
      for (int i = -1; i <= 1; i++) lcd.drawFastHLine(cx - 7, cy + i * 4, 14, CLOUD);
      break;
    case weather::Icon::Rain:
      cloud(cx, cy - 3, DARK);
      for (int i = -1; i <= 1; i++) lcd.drawLine(cx + i * 4, cy + 4, cx + i * 4 - 2, cy + 8, RAIN);
      break;
    case weather::Icon::Snow:
      cloud(cx, cy - 3, CLOUD);
      for (int i = -1; i <= 1; i++) lcd.fillCircle(cx + i * 4, cy + 6, 1, TFT_WHITE);
      break;
    case weather::Icon::Thunder:
      cloud(cx, cy - 3, DARK);
      lcd.drawLine(cx, cy + 2, cx - 2, cy + 6, SUN);
      lcd.drawLine(cx - 2, cy + 6, cx + 1, cy + 6, SUN);
      lcd.drawLine(cx + 1, cy + 6, cx - 1, cy + 9, SUN);
      break;
    default: break;
  }
}

void drawStatusBar(bool force) {
  weather::Data wd = weather::get();
  String weather = wd.valid ? String((int)lroundf(wd.temp)) : String("--");
  bool online = net::mode() == net::Mode::Online;
  int r = net::rssi();
  bool toast = millis() < toastUntil;
  String key = timeText() + weather + String(wd.code) + (wd.isDay ? "d" : "n") + (online ? "1" : "0") + String(r / 10) + (toast ? "T" : "") +
               (radar::alive() ? "R" : "");
  if (!force && key == lastStatusKey) return;
  lastStatusKey = key;
  lcd.fillRect(0, 0, W, STATUS_H, 0x18E3);
  lcd.setTextColor(TFT_WHITE);
  lcd.setFont(FONT_M);
  lcd.setTextDatum(textdatum_t::middle_left);
  lcd.drawString(timeText(), 6, STATUS_H / 2);
  lcd.setTextDatum(textdatum_t::middle_center);
  if (toast) {
    lcd.setTextColor(TFT_RED);
    lcd.drawString("Falsche PIN", W / 2, STATUS_H / 2);
  } else {
    // Symbol + Temperatur, Gradzeichen gezeichnet (Schrift ohne Sonderzeichen)
    int tw = lcd.textWidth(weather) + 12;
    int x0 = W / 2 - (18 + tw) / 2;
    if (wd.valid) drawWeatherIcon(x0 + 8, STATUS_H / 2, weather::iconFor(wd.code), wd.isDay);
    lcd.setTextDatum(textdatum_t::middle_left);
    lcd.drawString(weather, x0 + 20, STATUS_H / 2);
    if (wd.valid) {
      int dx = x0 + 20 + lcd.textWidth(weather) + 3;
      lcd.drawCircle(dx, STATUS_H / 2 - 5, 2, TFT_WHITE);
    }
  }
  if (radar::alive()) lcd.fillCircle(W - 32, STATUS_H / 2, 3, TFT_GREEN);
  drawWifiIcon(W - 24, 4, r, online);
}

void drawMusicBar() {
  int y = H - MUSIC_H;
  lcd.fillRect(0, y, W, MUSIC_H, 0x18E3);
  uint16_t c = TFT_WHITE;
  int cy = y + MUSIC_H / 2;
  int s = MUSIC_H / 4;
  int x1 = W / 6, x2 = W / 2, x3 = W * 5 / 6;
  // zurück ◀◀
  lcd.fillTriangle(x1, cy, x1 + s, cy - s, x1 + s, cy + s, c);
  lcd.fillTriangle(x1 - s, cy, x1, cy - s, x1, cy + s, c);
  // Play / Pause
  if (music::playing()) {
    lcd.fillRect(x2 - s, cy - s, s * 2 / 3, s * 2, c);
    lcd.fillRect(x2 + s / 3, cy - s, s * 2 / 3, s * 2, c);
  } else {
    lcd.fillTriangle(x2 - s * 2 / 3, cy - s, x2 - s * 2 / 3, cy + s, x2 + s, cy, c);
  }
  // vor ▶▶
  lcd.fillTriangle(x3, cy, x3 - s, cy - s, x3 - s, cy + s, c);
  lcd.fillTriangle(x3 + s, cy, x3, cy - s, x3, cy + s, c);
  lastPlaying = music::playing();
}

String address() {
  String ip = net::staIp();
  return ip.length() ? ip : String("192.168.4.1");
}

void drawCenterOverlayText(const String& l1, const String& l2) {
  center.setFont(FONT_S);
  center.setTextColor(TFT_WHITE, TFT_BLACK);
  center.setTextDatum(textdatum_t::bottom_center);
  center.drawString(l1, W / 2, CENTER_H - 22);
  center.drawString(l2, W / 2, CENTER_H - 6);
}

// Sprachbefehl und Nachrichten haben Vorrang vor dem Bilderrahmen: dann sind die Augen zu sehen
bool speechFocus() { return voice::state() == voice::State::Hoert || news::active(); }

// Hinweis zum Sprachbefehl oben im Augenbereich (Display-Schrift ohne Umlaute)
void drawSpeechOverlay() {
  String l1, l2;
  uint16_t col = TFT_CYAN;
  if (voice::state() == voice::State::Hoert) { l1 = "Ich hoere zu ..."; l2 = "Sag: \"newsletter\""; }
  else if (news::state() == news::State::Laedt) { l1 = "Nachrichten"; l2 = "werden geladen ..."; }
  else if (news::state() == news::State::Spielt) {
    l1 = "Nachrichten";
    l2 = "Tippen = Stopp";
    col = TFT_WHITE;
  } else return;
  center.setTextDatum(textdatum_t::top_center);
  center.setFont(FONT_M);
  center.setTextColor(col, TFT_BLACK);
  center.drawString(l1, W / 2, 6);
  center.setFont(FONT_S);
  center.setTextColor(0xBDF7, TFT_BLACK);
  center.drawString(l2, W / 2, 30);
}

void drawSetupScreen() {
  lcd.fillScreen(TFT_BLACK);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextDatum(textdatum_t::top_center);
  lcd.setFont(FONT_L);
  lcd.drawString("Einrichtung", W / 2, 6);
  lcd.setFont(FONT_S);
  String wifiQr = "WIFI:T:WPA;S:" + net::apSsid() + ";P:" + net::apPass() + ";;";
  int qr = quer ? 130 : 150;
  int qy = quer ? 40 : 40;
  int qx = quer ? 10 : (W - qr) / 2;
  lcd.qrcode(wifiQr.c_str(), qx, qy, qr);
  int ty = quer ? 44 : qy + qr + 8;
  int tx = quer ? qx + qr + 10 + (W - qx - qr - 10) / 2 : W / 2;
  lcd.drawString("1. Mit WLAN verbinden:", tx, ty);
  lcd.setTextColor(TFT_CYAN);
  lcd.drawString(net::apSsid(), tx, ty + 18);
  lcd.drawString("Passwort: " + net::apPass(), tx, ty + 36);
  lcd.setTextColor(TFT_WHITE);
  lcd.drawString("2. Einrichtung startet,", tx, ty + 60);
  lcd.drawString("sonst http://192.168.4.1", tx, ty + 78);
}

void drawSetupProgress() {
  String info;
  net::TestState st = net::testState(info);
  static net::TestState lastSt = net::TestState::Idle;
  if (st == lastSt) return;
  lastSt = st;
  int y = H - 26;
  lcd.fillRect(0, y, W, 26, TFT_BLACK);
  lcd.setFont(FONT_S);
  lcd.setTextDatum(textdatum_t::middle_center);
  if (st == net::TestState::Running) { lcd.setTextColor(TFT_YELLOW); lcd.drawString("WLAN wird getestet...", W / 2, y + 13); }
  if (st == net::TestState::Ok)      { lcd.setTextColor(TFT_GREEN);  lcd.drawString("WLAN ok, jetzt PIN festlegen", W / 2, y + 13); }
  if (st == net::TestState::Failed)  { lcd.setTextColor(TFT_RED);    lcd.drawString(info, W / 2, y + 13); }
}

void drawMessage() {
  lcd.fillScreen(TFT_BLACK);
  lcd.setTextColor(TFT_WHITE);
  lcd.setTextDatum(textdatum_t::middle_center);
  xSemaphoreTake(msgMtx, portMAX_DELAY);
  String t = msgTitle, l = msgLine;
  xSemaphoreGive(msgMtx);
  lcd.setFont(FONT_L);
  lcd.drawString(t, W / 2, H / 2 - 16);
  lcd.setFont(FONT_M);
  lcd.drawString(l, W / 2, H / 2 + 16);
}

void drawResetConfirm() {
  lcd.fillScreen(TFT_BLACK);
  lcd.setTextDatum(textdatum_t::middle_center);
  lcd.setFont(FONT_L);
  lcd.setTextColor(TFT_ORANGE);
  lcd.drawString("Werkszustand?", W / 2, H / 2 - 40);
  lcd.setFont(FONT_M);
  lcd.setTextColor(TFT_WHITE);
  lcd.drawString("WLAN, PIN und", W / 2, H / 2);
  lcd.drawString("Einstellungen entfernen.", W / 2, H / 2 + 20);
  lcd.drawString("Zum Ausfuehren tippen", W / 2, H / 2 + 50);
  lcd.setTextColor(0x8410);
  lcd.drawString("(Bilder bleiben)", W / 2, H / 2 + 72);
}

// ---------------------------------------------------------------------------------------------
// Augen + Radar

void updateEyes(uint32_t now) {
  bool has = false;
  float gaze = 0, dist = 0;
  if (cfg.radar) {
    radar::Reading r = radar::latest();
    if (r.atMs && now - r.atMs < 500) {
      // Ziel wählen: nächstes, aber beim bisherigen bleiben, solange kein anderes 0,3 m näher ist
      int best = -1, keep = -1;
      float bestD = 1e9, keepD = 1e9;
      for (int i = 0; i < 3; i++) {
        if (!r.t[i].valid) continue;
        float x = r.t[i].x, y = r.t[i].y;
        float d = sqrtf(x * x + y * y);
        if (d < bestD) { bestD = d; best = i; }
        if (hasTrack) {
          float j = hypotf(x - trackX, y - trackY);
          if (j < 400 && d < keepD) { keepD = d; keep = i; }
        }
      }
      int pick = (keep >= 0 && keepD - bestD < 300) ? keep : best;
      if (pick >= 0) {
        trackX = r.t[pick].x;
        trackY = r.t[pick].y;
        hasTrack = true;
        has = true;
        float angle = atan2f(trackX, trackY) * 180.0f / (float)M_PI;
        gaze = angle / 60.0f;
        if (gaze > 1) gaze = 1;
        if (gaze < -1) gaze = -1;
        if (cfg.spiegeln) gaze = -gaze;
        dist = sqrtf(trackX * trackX + trackY * trackY) / 1000.0f;
      } else {
        hasTrack = false;
      }
    }
  }
  eyes.update(now, has, gaze, dist);
}

void renderEyes(uint32_t now, bool noPhotosHint) {
  eyes.draw(center, cfg.farbe);
  drawSpeechOverlay();
  if (now < infoUntil) {
    drawCenterOverlayText("http://" MDNS_NAME ".local", address());
  } else if (noPhotosHint) {
    drawCenterOverlayText("Noch keine Bilder.", "Hochladen: http://" + address());
  }
  center.pushSprite(0, CENTER_Y);
}

// ---------------------------------------------------------------------------------------------
// Bilderrahmen

void refreshPhotoList() {
  if (photoRev == photos::revision() && photoSettingsRev == settingsRev) return;
  uint32_t curId = (photoIdx >= 0 && photoIdx < (int)photoIds.size()) ? photoIds[photoIdx] : 0;
  photoIds = photos::orderedIds(cfg.reihenfolge);
  photoRev = photos::revision();
  photoSettingsRev = settingsRev;
  photoIdx = -1;
  for (size_t i = 0; i < photoIds.size(); i++) if (photoIds[i] == curId) photoIdx = i;
  if (photoIdx < 0) { nextPhotoMs = 0; }   // gezeigtes Bild gelöscht: sofort nächstes
}

void showPhoto(int idx) {
  if (photoIds.empty()) return;
  photoIdx = (idx % (int)photoIds.size() + photoIds.size()) % photoIds.size();
  String p = photos::path(photoIds[photoIdx], quer);
  photos::lock();
  lcd.startWrite();
  lcd.fillScreen(TFT_BLACK);
  bool ok = lcd.drawJpgFile(photos::fs(), p.c_str(), 0, 0);
  lcd.endWrite();
  photos::unlock();
  if (!ok) log_w("Bild %s nicht lesbar", p.c_str());
  photoDrawn = true;
  nextPhotoMs = millis() + cfg.intervallS * 1000UL;
}

// ---------------------------------------------------------------------------------------------
// Touch

void handleTap(int x, int y, uint32_t now) {
  if (shown == Screen::ResetConfirm) {
    settings::factoryReset();
    ui::showMessage("Werkszustand", "Neustart...", 3000);
    delay(800);
    ESP.restart();
    return;
  }
  if (shown != Screen::Normal) return;
  bool photoMode = cfg.ansicht == ViewMode::Bilderrahmen && !photoIds.empty() && !speechFocus();
  if (y < H - MUSIC_H && news::active()) {   // Tippen auf Augen oder Foto stoppt die Nachrichten
    news::stop();
    return;
  }
  if (photoMode && !barsVisible) {
    barsUntil = now + 5000;   // Leisten einblenden
    return;
  }
  if (y >= H - MUSIC_H) {
    if (x < W / 3) music::prev();
    else if (x < W * 2 / 3) music::togglePlay();
    else music::next();
    drawMusicBar();
    if (photoMode) barsUntil = now + 5000;
    return;
  }
  if (photoMode) {
    barsUntil = 0;   // Tippen auf das Foto blendet die Leisten wieder aus
    return;
  }
  infoUntil = now + 10000;
}

void handleSwipe(int dx, uint32_t now) {
  if (shown != Screen::Normal || cfg.ansicht != ViewMode::Bilderrahmen || photoIds.empty()) return;
  showPhoto(photoIdx + (dx < 0 ? 1 : -1));
  barsVisible = false;
  barsUntil = 0;
}

void pollTouch(uint32_t now) {
  int32_t x, y;
  bool pressed = lcd.getTouch(&x, &y) > 0;
  if (pressed && !touching) {
    touching = true;
    tx0 = txLast = x;
    ty0 = tyLast = y;
    touchSwallow = !screenOn;   // erste Berührung weckt nur
    if (inOffWindow()) wakeUntil = now + cfg.wachS * 1000UL;
  } else if (pressed) {
    txLast = x;
    tyLast = y;
    if (inOffWindow()) wakeUntil = now + cfg.wachS * 1000UL;
  } else if (!pressed && touching) {
    touching = false;
    if (touchSwallow) return;
    int dx = txLast - tx0, dy = tyLast - ty0;
    if (abs(dx) > 50 && abs(dx) > abs(dy) * 2) handleSwipe(dx, now);
    else if (abs(dx) < 15 && abs(dy) < 15) handleTap(tx0, ty0, now);
  }
}

// ---------------------------------------------------------------------------------------------

void frame() {
  uint32_t now = millis();

  if (settings::revision() != settingsRev) {
    Settings old = cfg;
    cfg = settings::get();
    bool first = settingsRev == 0;
    settingsRev = settings::revision();
    if (first || old.ausrichtung != cfg.ausrichtung) applyLayout();
    if (first || old.ansicht != cfg.ansicht) { needFull = true; photoDrawn = false; nextPhotoMs = 0; }
    setBacklight(screenOn);
  }

  if (resetConfirmRequested) {
    resetConfirmRequested = false;
    resetConfirmUntil = now + 10000;
    wakeUntil = now + 15000;
  }
  if (auth::consumeWrongPinFlag()) toastUntil = now + 3000;

  // Was soll zu sehen sein?
  Screen want = Screen::Normal;
  if (net::mode() == net::Mode::Setup) want = Screen::Setup;
  if (now < resetConfirmUntil) want = Screen::ResetConfirm;
  if (now < msgUntil) want = Screen::Message;

  // Bildschirm an/aus
  bool on = !inOffWindow() || now < wakeUntil || want != Screen::Normal || speechFocus();
  if (on != screenOn) {
    screenOn = on;
    setBacklight(on);
    if (on) needFull = true;
  }

  pollTouch(now);
  if (!screenOn) return;   // Zeichnen pausiert

  if (msgDirty && want == Screen::Message) { msgDirty = false; shown = Screen::None; }
  if (want != shown || needFull) {
    shown = want;
    needFull = false;
    lastStatusKey = "";
    photoDrawn = false;
    switch (want) {
      case Screen::Setup: drawSetupScreen(); break;
      case Screen::Message: drawMessage(); break;
      case Screen::ResetConfirm: drawResetConfirm(); break;
      case Screen::Normal:
        lcd.fillScreen(TFT_BLACK);
        barsVisible = true;
        drawStatusBar(true);
        drawMusicBar();
        break;
      default: break;
    }
  }

  if (shown == Screen::Setup) { drawSetupProgress(); return; }
  if (shown != Screen::Normal) return;

  // Normalbetrieb
  refreshPhotoList();
  bool photoMode = cfg.ansicht == ViewMode::Bilderrahmen && !photoIds.empty() && !speechFocus();

  if (photoMode) {
    bool wantBars = now < barsUntil;
    if (!photoDrawn || now >= nextPhotoMs) {
      showPhoto(photoDrawn ? photoIdx + 1 : (photoIdx < 0 ? 0 : photoIdx));
      barsVisible = false;
    }
    if (wantBars && !barsVisible) {
      barsVisible = true;
      drawStatusBar(true);
      drawMusicBar();
    } else if (!wantBars && barsVisible) {
      barsVisible = false;
      showPhoto(photoIdx);   // Leisten wieder entfernen
    }
    if (barsVisible) drawStatusBar(false);
    return;
  }

  photoDrawn = false;   // nach Sprachbefehl/Nachrichten das Foto neu zeichnen
  if (!barsVisible) {   // aus dem Bilderrahmen zurück
    barsVisible = true;
    lcd.fillScreen(TFT_BLACK);
    drawStatusBar(true);
    drawMusicBar();
  }
  if (now - lastStatusDraw > 1000) {
    lastStatusDraw = now;
    drawStatusBar(false);
  }
  if (lastPlaying != music::playing()) drawMusicBar();
  updateEyes(now);
  renderEyes(now, cfg.ansicht == ViewMode::Bilderrahmen);
}

void task(void*) {
  for (;;) {
    uint32_t t0 = millis();
    frame();
    uint32_t dt = millis() - t0;
    vTaskDelay(pdMS_TO_TICKS(dt < 33 ? 33 - dt : 1));
  }
}

}  // namespace

namespace ui {

void initDisplay() {
  msgMtx = xSemaphoreCreateMutex();
  lcd.init();
  lcd.setBrightness(0);
  lcd.fillScreen(TFT_BLACK);
}

void start() { xTaskCreatePinnedToCore(task, "ui", 8192, nullptr, 2, nullptr, 1); }

void requestFactoryResetConfirm() { resetConfirmRequested = true; }

void showMessage(const String& title, const String& line, uint32_t ms) {
  xSemaphoreTake(msgMtx, portMAX_DELAY);
  msgTitle = title;
  msgLine = line;
  xSemaphoreGive(msgMtx);
  msgUntil = millis() + ms;
  msgDirty = true;
}

}  // namespace ui
