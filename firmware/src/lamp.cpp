#include "lamp.h"
#include "settings.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <ESPmDNS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <vector>

namespace {
enum class Cmd : uint8_t { On, Off, Toggle, Color, Scene, Refresh };
struct Msg {
  Cmd cmd;
  uint32_t color;
  char scene[41];
};

struct Scene {
  String id, name, kind;
};

QueueHandle_t queue;
SemaphoreHandle_t mtx;
bool reachable = false;
bool isOn = false;              // Stand laut DeskBuddy (der Lightcontroller meldet „an“ nicht zurück)
String activeScene;             // laut Lightcontroller
String lastError;
std::vector<Scene> scenes;
uint32_t lastRefresh = 0;

// "name.local:8088" → IP per mDNS auflösen; sonst unverändert
String baseUrl(const String& adr) {
  String host = adr, port = "8088";
  int c = adr.lastIndexOf(':');
  if (c > 0) { host = adr.substring(0, c); port = adr.substring(c + 1); }
  if (host.endsWith(".local")) {
    IPAddress ip = MDNS.queryHost(host.substring(0, host.length() - 6), 2000);
    if (ip != IPAddress()) host = ip.toString();
  }
  return "http://" + host + ":" + port;
}

int request(const String& base, const char* method, const String& path, const String& body, String* resp) {
  HTTPClient http;
  http.setTimeout(4000);
  http.setConnectTimeout(3000);
  if (!http.begin(base + path)) return -1;
  if (body.length()) http.addHeader("Content-Type", "application/json");
  int code = http.sendRequest(method, body);
  if (resp && code > 0) *resp = http.getString();
  http.end();
  return code;
}

String colorHex(uint32_t c) {
  char b[8];
  snprintf(b, sizeof b, "#%06lX", (unsigned long)(c & 0xFFFFFF));
  return b;
}

void setResult(int code, const char* what) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  reachable = code > 0;
  if (code >= 200 && code < 300) lastError = "";
  else if (code <= 0) lastError = "Lightcontroller nicht erreichbar";
  else lastError = String(what) + ": HTTP " + code;
  xSemaphoreGive(mtx);
}

void setState(bool on, const String& scene) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  isOn = on;
  activeScene = scene;
  xSemaphoreGive(mtx);
}

void doRefresh(const String& base) {
  String resp;
  int code = request(base, "GET", "/api/scenes", "", &resp);
  setResult(code, "Szenen");
  if (code != 200) return;
  JsonDocument doc;
  if (deserializeJson(doc, resp)) return;
  std::vector<Scene> list;
  for (JsonObject s : doc["scenes"].as<JsonArray>()) {
    Scene sc{s["id"] | "", s["name"] | "", s["kind"] | ""};
    if (sc.kind == "music") continue;   // braucht das Mikrofon der Lightcontroller-Seite
    list.push_back(sc);
  }
  xSemaphoreTake(mtx, portMAX_DELAY);
  scenes = list;
  activeScene = doc["active"].isNull() ? "" : String(doc["active"]["id"] | "");
  if (activeScene.length()) isOn = true;
  xSemaphoreGive(mtx);
}

void task(void*) {
  for (;;) {
    Msg m;
    bool got = xQueueReceive(queue, &m, pdMS_TO_TICKS(1000)) == pdTRUE;
    Settings s = settings::get();
    if (s.lampeAdresse.isEmpty() || WiFi.status() != WL_CONNECTED) {
      if (got && m.cmd != Cmd::Refresh) {
        xSemaphoreTake(mtx, portMAX_DELAY);
        lastError = s.lampeAdresse.isEmpty() ? "Lampe nicht eingerichtet" : "kein WLAN";
        xSemaphoreGive(mtx);
      }
      continue;
    }
    if (!got) {
      if (millis() - lastRefresh > 60000 || !lastRefresh) {
        lastRefresh = millis();
        doRefresh(baseUrl(s.lampeAdresse));
      }
      continue;
    }
    String base = baseUrl(s.lampeAdresse);
    String target = "/api/receivers/" + s.lampeZiel;
    if (m.cmd == Cmd::Toggle) {
      xSemaphoreTake(mtx, portMAX_DELAY);
      m.cmd = isOn ? Cmd::Off : Cmd::On;
      xSemaphoreGive(mtx);
    }
    int code = 0;
    switch (m.cmd) {
      case Cmd::On:
      case Cmd::Color: {
        uint32_t c = m.cmd == Cmd::Color ? m.color : s.lampeFarbe;
        request(base, "POST", "/api/scenes/stop", "", nullptr);
        code = request(base, "POST", target + "/fill", "{\"color\":\"" + colorHex(c) + "\"}", nullptr);
        setResult(code, "Einschalten");
        if (code == 200) setState(true, "");
        break;
      }
      case Cmd::Off:
        request(base, "POST", "/api/scenes/stop", "", nullptr);
        code = request(base, "POST", target + "/off", "", nullptr);
        setResult(code, "Ausschalten");
        if (code == 200) setState(false, "");
        break;
      case Cmd::Scene:
        code = request(base, "POST", String("/api/scenes/") + m.scene + "/start", "", nullptr);
        setResult(code, "Szene");
        if (code == 200) setState(true, m.scene);
        break;
      case Cmd::Refresh:
        lastRefresh = millis();
        doRefresh(base);
        break;
      default: break;
    }
  }
}

void send(Cmd c, uint32_t color = 0, const String& scene = "") {
  Msg m{c, color, {0}};
  strlcpy(m.scene, scene.c_str(), sizeof m.scene);
  xQueueSend(queue, &m, 0);
}
}  // namespace

namespace lamp {

void begin() {
  mtx = xSemaphoreCreateMutex();
  queue = xQueueCreate(8, sizeof(Msg));
  xTaskCreatePinnedToCore(task, "lampe", 6144, nullptr, 1, nullptr, 0);
}

bool configured() { return settings::get().lampeAdresse.length() > 0; }
void on() { send(Cmd::On); }
void off() { send(Cmd::Off); }
void toggle() { send(Cmd::Toggle); }
void setColor(uint32_t rgb) { send(Cmd::Color, rgb); }
void refreshSoon() { send(Cmd::Refresh); }

void startScene(const String& id) {
  for (char c : id) if (!(isalnum((unsigned char)c) || c == '_' || c == '-')) return;
  if (id.isEmpty() || id.length() > 40) return;
  send(Cmd::Scene, 0, id);
}

void toJson(JsonObject out) {
  xSemaphoreTake(mtx, portMAX_DELAY);
  out["eingerichtet"] = configured();
  out["erreichbar"] = reachable;
  out["an"] = isOn;
  out["szene"] = activeScene;
  if (lastError.length()) out["fehler"] = lastError;
  JsonArray arr = out["szenen"].to<JsonArray>();
  for (auto& s : scenes) {
    JsonObject o = arr.add<JsonObject>();
    o["id"] = s.id;
    o["name"] = s.name;
  }
  xSemaphoreGive(mtx);
}

}  // namespace lamp
