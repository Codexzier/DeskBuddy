#include "voice.h"
#include "config.h"
#include "settings.h"
#include "news.h"
#include <ESP_SR.h>
#include <driver/i2s_std.h>
#include <esp_partition.h>
#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace {
using voice::State;

// Befehle für MultiNet5 (Phoneme mit tool/multinet_g2p.py aus esp-sr erzeugt, CMU-Wörterbuch:
// newsletter = N UW1 Z L EH2 T ER0). Die zweite Variante deckt die britische Aussprache „njuːz“ ab.
enum : int { CMD_NEWSLETTER = 0 };
const sr_cmd_t COMMANDS[] = {
  {CMD_NEWSLETTER, "newsletter", "NoZLfTk"},
  {CMD_NEWSLETTER, "newsletter (nju)", "NYoZLfTk"},
};

i2s_chan_handle_t rx = nullptr;
i2s_std_gpio_config_t rxGpio = {};
SemaphoreHandle_t micMtx;
std::atomic<bool> micOwned{false};     // Mikrofon-Kanal gibt gerade die Takte aus
std::atomic<bool> enabled{false};      // Einstellung „Sprachbefehl aktiv“
std::atomic<State> cur{State::Aus};
bool modelOk = false;
bool srRunning = false;
int16_t* stereo = nullptr;
size_t stereoLen = 0;
float energy[2] = {0, 0};

void led(uint8_t r, uint8_t g, uint8_t b) { rgbLedWrite(PIN_STATUS_LED, r, g, b); }

void setState(State s) {
  State old = cur.exchange(s);
  if (old == s) return;
  if (s == State::Hoert) led(0, 0, 40);   // blau: hört zu
  else if (old == State::Hoert) led(0, 0, 0);
}

bool modelPresent() {
  const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, SR_MODEL_PARTITION);
  if (!p) return false;
  uint8_t h[8];
  if (esp_partition_read(p, 0, h, sizeof h) != ESP_OK) return false;
  uint32_t n;
  memcpy(&n, h, 4);
  return n >= 1 && n <= 16 && (h[4] == 'w' || h[4] == 'm') && h[5] == 'n';   // „wn…“ / „mn…“
}

// Takt-Pins an die Ausgänge von I2S0 (Player). Die Zuordnung entspricht Audio::setPinout().
void routeToSpeaker() {
  esp_rom_gpio_connect_out_signal(PIN_I2S_MCLK, I2S0_MCLK_OUT_IDX, false, false);
  esp_rom_gpio_connect_out_signal(PIN_I2S_BCLK, I2S0O_BCK_OUT_IDX, false, false);
  esp_rom_gpio_connect_out_signal(PIN_I2S_WS, I2S0O_WS_OUT_IDX, false, false);
}

bool createRx() {
  i2s_chan_config_t cc = I2S_CHANNEL_DEFAULT_CONFIG(I2S_NUM_1, I2S_ROLE_MASTER);
  cc.dma_desc_num = 6;
  cc.dma_frame_num = 256;
  if (i2s_new_channel(&cc, nullptr, &rx) != ESP_OK) return false;
  i2s_std_config_t sc = {};
  sc.clk_cfg = I2S_STD_CLK_DEFAULT_CONFIG(SR_SAMPLE_RATE);
  sc.clk_cfg.mclk_multiple = I2S_MCLK_MULTIPLE_256;   // wie der Player: Codec bleibt auf 256 × fs
  sc.slot_cfg = I2S_STD_PHILIPS_SLOT_DEFAULT_CONFIG(I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO);
  sc.slot_cfg.slot_bit_width = I2S_SLOT_BIT_WIDTH_32BIT;   // BCLK = 64 × fs wie beim Player
  rxGpio.mclk = (gpio_num_t)PIN_I2S_MCLK;
  rxGpio.bclk = (gpio_num_t)PIN_I2S_BCLK;
  rxGpio.ws = (gpio_num_t)PIN_I2S_WS;
  rxGpio.dout = I2S_GPIO_UNUSED;
  rxGpio.din = (gpio_num_t)PIN_I2S_DIN;
  sc.gpio_cfg = rxGpio;
  if (i2s_channel_init_std_mode(rx, &sc) != ESP_OK) return false;
  return true;
}

// Liefert Mono-Daten an ESP-SR. Der ES8311 hat ein Mikrofon; auf welchem Kanal es liegt, wird über die
// mittlere Lautstärke beider Kanäle bestimmt.
esp_err_t fill(void*, void* out, size_t len, size_t* bytesRead, uint32_t) {
  *bytesRead = 0;
  if (!micOwned || !enabled) {
    vTaskDelay(pdMS_TO_TICKS(50));
    return ESP_FAIL;
  }
  if (stereoLen < len * 2) {
    free(stereo);
    stereo = (int16_t*)heap_caps_malloc(len * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    stereoLen = stereo ? len * 2 : 0;
    if (!stereo) return ESP_ERR_NO_MEM;
  }
  xSemaphoreTake(micMtx, portMAX_DELAY);
  size_t got = 0;
  esp_err_t err = micOwned ? i2s_channel_read(rx, stereo, len * 2, &got, 200) : ESP_FAIL;
  xSemaphoreGive(micMtx);
  if (err != ESP_OK) return err;
  size_t frames = got / 4;
  uint32_t sum[2] = {0, 0};
  for (size_t i = 0; i < frames; i++) {
    sum[0] += abs(stereo[i * 2]);
    sum[1] += abs(stereo[i * 2 + 1]);
  }
  for (int c = 0; c < 2; c++) energy[c] = energy[c] * 0.95f + (frames ? (float)sum[c] / frames : 0) * 0.05f;
  int ch = energy[1] > energy[0] * 1.5f ? 1 : 0;
  int16_t* o = (int16_t*)out;
  for (size_t i = 0; i < frames; i++) o[i] = stereo[i * 2 + ch];
  *bytesRead = frames * 2;
  return ESP_OK;
}

void onEvent(void*, sr_event_t ev, int cmd, int) {
  switch (ev) {
    case SR_EVENT_WAKEWORD: break;
    case SR_EVENT_WAKEWORD_CHANNEL:
      sr_set_mode(SR_MODE_COMMAND);
      setState(State::Hoert);
      break;
    case SR_EVENT_TIMEOUT:
      sr_set_mode(SR_MODE_WAKEWORD);
      setState(micOwned ? State::Lauscht : State::Pausiert);
      break;
    case SR_EVENT_COMMAND:
      sr_set_mode(SR_MODE_WAKEWORD);
      setState(micOwned ? State::Lauscht : State::Pausiert);
      if (cmd == CMD_NEWSLETTER) news::request();
      break;
    default: break;
  }
}

State idleState() {
  if (!modelOk) return State::ModellFehlt;
  if (!enabled) return State::Aus;
  if (!srRunning) return State::Startet;
  return micOwned ? State::Lauscht : State::Pausiert;
}

void task(void*) {
  uint32_t rev = UINT32_MAX;
  for (;;) {
    if (settings::revision() != rev) {
      rev = settings::revision();
      enabled = settings::get().spracheAktiv;
      if (enabled && modelOk && !srRunning && rx) {
        setState(State::Startet);
        esp_err_t e = sr_start(fill, nullptr, SR_CHANNELS_MONO, SR_MODE_WAKEWORD, "MNN", COMMANDS,
                               sizeof(COMMANDS) / sizeof(COMMANDS[0]), onEvent, nullptr);
        srRunning = e == ESP_OK;
        if (!srRunning) {
          log_e("Spracherkennung startet nicht: %s", esp_err_to_name(e));
          setState(State::Fehler);
          continue;
        }
        log_i("Spracherkennung läuft: \"Hi ESP\" + \"newsletter\"");
      }
      State s = cur;
      if (s != State::Hoert && s != State::Fehler) setState(idleState());
    }
    vTaskDelay(pdMS_TO_TICKS(500));
  }
}
}  // namespace

namespace voice {

void begin() {
  micMtx = xSemaphoreCreateMutex();
  led(0, 0, 0);
  modelOk = modelPresent();
  if (!modelOk) log_w("Sprachmodell fehlt: einmalig 'pio run -t uploadmodel' ausführen");
  if (!createRx()) {
    log_e("I2S-Eingang (Mikrofon) nicht gestartet");
    rx = nullptr;
    setState(State::Fehler);
    routeToSpeaker();
    return;
  }
  // Mikrofon übernimmt die Takte, solange nichts abgespielt wird
  i2s_channel_enable(rx);
  micOwned = true;
  setState(modelOk ? State::Startet : State::ModellFehlt);
  // Modelle laden dauert ca. 1 s und braucht PSRAM: eigene Task auf Kern 0
  xTaskCreatePinnedToCore(task, "sprache", 6144, nullptr, 2, nullptr, 0);
}

void releaseMic() {
  if (!rx) return;
  xSemaphoreTake(micMtx, portMAX_DELAY);
  if (micOwned) {
    micOwned = false;
    i2s_channel_disable(rx);
    routeToSpeaker();
  }
  xSemaphoreGive(micMtx);
  State s = cur;
  if (s == State::Lauscht || s == State::Hoert) setState(State::Pausiert);
}

void reclaimMic() {
  if (!rx) return;
  xSemaphoreTake(micMtx, portMAX_DELAY);
  if (!micOwned) {
    i2s_channel_reconfig_std_gpio(rx, &rxGpio);   // Takt-Pins wieder an I2S1
    i2s_channel_enable(rx);
    micOwned = true;
  }
  xSemaphoreGive(micMtx);
  if (cur == State::Pausiert) setState(idleState());
}

State state() { return cur; }

void toJson(JsonObject out) {
  static const char* NAMES[] = {"aus", "modell_fehlt", "fehler", "startet", "lauscht", "hoert", "pausiert"};
  out["aktiv"] = (bool)enabled;
  out["zustand"] = NAMES[(int)cur.load()];
  out["modell"] = modelOk;
  out["wake_word"] = "Hi ESP";
  out["befehl"] = "newsletter";
}

}  // namespace voice
