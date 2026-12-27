#include "web_server.h"

#include <ArduinoJson.h>
#include <ESP.h>
#include <Update.h>
#include <WebServer.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>

#include "config.h"
#include "display_mod.h"
#include "logs.h"
#include "mqtt_mod.h"
#include "storage.h"
#include "sys.h"
#include "web_assets.h"
#include "wifi_mgr.h"

namespace {

WebServer server(80);
char s_etag[24] = "";

// ---------------------------------------------------------------- helpers

bool authEnabled() { return WEB_AUTH_PASSWORD[0] != '\0'; }
// В SETUP_AP авторизация не блокирует первичную настройку.
bool authRequiredNow() { return authEnabled() && !wifi_mgr::setupMode(); }

bool authValid() {
  if (!authRequiredNow()) return true;
  return server.authenticate(WEB_AUTH_USER, WEB_AUTH_PASSWORD);
}

bool requireAuth() {
  if (authValid()) return true;
  server.requestAuthentication(BASIC_AUTH, "START", "Auth required");
  return false;
}

void sendJson(int code, const JsonDocument& doc) {
  String out;
  serializeJson(doc, out);
  server.send(code, "application/json; charset=utf-8", out);
}

void sendError(int code, const char* msg) {
  JsonDocument d;
  d["error"] = msg;
  sendJson(code, d);
}

void sendState(int code, const char* state) {
  JsonDocument d;
  d["state"] = state;
  sendJson(code, d);
}

bool readJsonBody(JsonDocument& doc, String& err) {
  if (!server.hasArg("plain")) {
    err = "body must be JSON";
    return false;
  }
  const String& body = server.arg("plain");
  if (body.length() > 4096) {
    err = "body too large";
    return false;
  }
  if (deserializeJson(doc, body) != DeserializationError::Ok) {
    err = "invalid JSON";
    return false;
  }
  if (!doc.is<JsonObject>()) {
    err = "JSON object expected";
    return false;
  }
  return true;
}

// ---------------------------------------------------------------- config

struct Config {
  String deviceName;
  String ntpServer;
  int32_t tzOffsetMin;
};

Config loadConfig() {
  Config c;
  c.deviceName = storage::getString("dev_name", START_DEVICE_NAME);
  c.ntpServer = storage::getString("ntp", NTP_DEFAULT);
  c.tzOffsetMin = storage::getInt("tz", 0);
  return c;
}

bool validDeviceName(const String& s) {
  if (s.length() == 0 || s.length() > 32) return false;
  for (size_t i = 0; i < s.length(); i++) {
    uint8_t c = (uint8_t)s[i];
    if (c < 0x20 || c == 0x7F) return false;
  }
  return true;
}

bool validNtpServer(const String& s) {
  if (s.length() == 0 || s.length() > 64) return false;
  for (size_t i = 0; i < s.length(); i++) {
    char c = s[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '.' || c == '-' || c == '_';
    if (!ok) return false;
  }
  return true;
}

bool validTz(int32_t v) { return v >= -720 && v <= 840; }

void fillConfig(JsonObject o) {
  Config c = loadConfig();
  o["device_name"] = c.deviceName;
  o["ntp_server"] = c.ntpServer;
  o["tz_offset_min"] = c.tzOffsetMin;
}

// Разбирает и валидирует поля config из объекта; отсутствующие поля не меняются.
bool parseConfigFields(JsonObjectConst o, Config& c, String& err) {
  if (!o["device_name"].isNull()) {
    if (!o["device_name"].is<const char*>()) {
      err = "device_name must be string";
      return false;
    }
    String v = o["device_name"].as<const char*>();
    v.trim();
    if (!validDeviceName(v)) {
      err = "device_name must be 1..32 printable chars";
      return false;
    }
    c.deviceName = v;
  }
  if (!o["ntp_server"].isNull()) {
    if (!o["ntp_server"].is<const char*>()) {
      err = "ntp_server must be string";
      return false;
    }
    String v = o["ntp_server"].as<const char*>();
    v.trim();
    if (!validNtpServer(v)) {
      err = "ntp_server must be a hostname (1..64 chars)";
      return false;
    }
    c.ntpServer = v;
  }
  if (!o["tz_offset_min"].isNull()) {
    if (!o["tz_offset_min"].is<int>()) {
      err = "tz_offset_min must be integer";
      return false;
    }
    int32_t v = o["tz_offset_min"].as<int32_t>();
    if (!validTz(v)) {
      err = "tz_offset_min out of range (-720..840)";
      return false;
    }
    c.tzOffsetMin = v;
  }
  return true;
}

void applyConfig(const Config& c) {
  Config old = loadConfig();
  storage::setString("dev_name", c.deviceName);
  storage::setString("ntp", c.ntpServer);
  storage::setInt("tz", c.tzOffsetMin);
  if (old.ntpServer != c.ntpServer || old.tzOffsetMin != c.tzOffsetMin) wifi_mgr::restartNtp();
  if (old.deviceName != c.deviceName) logs::add("Настройки: device_name = %s", c.deviceName.c_str());
}

void handleConfigGet() {
  JsonDocument d;
  fillConfig(d.to<JsonObject>());
  sendJson(200, d);
}

void handleConfigPost() {
  if (!requireAuth()) return;
  JsonDocument d;
  String err;
  if (!readJsonBody(d, err)) {
    sendError(400, err.c_str());
    return;
  }
  Config c = loadConfig();
  if (!parseConfigFields(d.as<JsonObjectConst>(), c, err)) {
    sendError(400, err.c_str());
    return;
  }
  applyConfig(c);
  logs::add("API: config обновлён");
  handleConfigGet();
}

// ---------------------------------------------------------------- status

void handleStatus() {
  JsonDocument d;
  Config c = loadConfig();

  const esp_partition_t* nextOta = esp_ota_get_next_update_partition(NULL);
  size_t otaFree = nextOta ? nextOta->size : 0;

  d["device"] = c.deviceName;
  d["board"] = START_BOARD_NAME;
  d["version"] = START_VERSION;
  d["uptime_ms"] = (uint32_t)millis();
  d["heap_free"] = (uint32_t)ESP.getFreeHeap();
  d["wifi_connected"] = wifi_mgr::connected();
  d["wifi_mode"] = wifi_mgr::modeName();
  d["setup_mode"] = wifi_mgr::setupMode();
  d["ssid"] = wifi_mgr::ssid();
  d["ip"] = wifi_mgr::ip().toString();
  d["rssi"] = wifi_mgr::rssi();
  d["internet_checked"] = wifi_mgr::internetChecked();
  d["internet_connected"] = wifi_mgr::internetConnected();
  d["internet_state"] = wifi_mgr::internetStateName();
  d["wifi_candidate_state"] = wifi_mgr::candidateStateName();
  d["recovery_mode"] = sys::recoveryMode();
  d["boot_failures"] = sys::bootFailures();
  d["web_ota_enabled"] = true;  // POST /api/ota активен, пока работает HTTP-сервер
  d["arduino_ota_ready"] = sys::arduinoOtaReady();
  d["mqtt_enabled"] = mqtt_mod::enabled();
  d["ble_enabled"] = false;     // BLE в START не реализован (заготовка модуля)
  d["display_enabled"] = display_mod::enabled();
  d["ota_free_bytes"] = (uint32_t)otaFree;
  d["reset_reason"] = sys::resetReasonName();
  d["auth_required"] = authRequiredNow();
  sendJson(200, d);
}

void handleModules() {
  JsonDocument d;
  JsonArray arr = d.to<JsonArray>();

  {
    JsonObject o = arr.add<JsonObject>();
    bool ok = display_mod::enabled();
    o["id"] = "tft";
    o["name"] = "TFT ST7789 + Touch XPT2046";
    o["enabled"] = ok;
    o["has_settings"] = true;
    o["state"] = ok ? "ready" : "not_detected";
  }
  {
    JsonObject o = arr.add<JsonObject>();
    bool en = mqtt_mod::enabled();
    o["id"] = "mqtt";
    o["name"] = "MQTT (PubSubClient)";
    o["enabled"] = en;
    o["has_settings"] = true;
    o["state"] = en ? (mqtt_mod::connected() ? "connected" : "disconnected") : "disabled";
  }
  {
    JsonObject o = arr.add<JsonObject>();
    o["id"] = "ble";
    o["name"] = "BLE";
    o["enabled"] = false;
    o["has_settings"] = false;
    o["state"] = "not_implemented";
  }
  sendJson(200, d);
}

// ---------------------------------------------------------------- display

void fillDisplay(JsonObject o) {
  o["brightness"] = display_mod::brightness();
  o["rotation"] = display_mod::rotation();
  o["mirror_x"] = display_mod::mirrorX();
  o["mirror_y"] = display_mod::mirrorY();
  o["test_pattern"] = false;  // разовое действие, в NVS не хранится
}

void handleDisplayGet() {
  if (!display_mod::enabled()) {
    sendError(404, "display not available");
    return;
  }
  JsonDocument d;
  fillDisplay(d.to<JsonObject>());
  sendJson(200, d);
}

void handleDisplayPost() {
  if (!requireAuth()) return;
  if (!display_mod::enabled()) {
    sendError(404, "display not available");
    return;
  }
  JsonDocument d;
  String err;
  if (!readJsonBody(d, err)) {
    sendError(400, err.c_str());
    return;
  }
  JsonObjectConst o = d.as<JsonObjectConst>();

  bool hasBrightness = false, hasRotation = false, hasMirrorX = false, hasMirrorY = false, testPattern = false;
  int brightnessVal = 0, rotationVal = 0;
  bool mirrorXVal = false, mirrorYVal = false;

  if (!o["brightness"].isNull()) {
    if (!o["brightness"].is<int>()) {
      sendError(400, "brightness must be integer 0..100");
      return;
    }
    brightnessVal = o["brightness"].as<int>();
    if (brightnessVal < 0 || brightnessVal > 100) {
      sendError(400, "brightness out of range (0..100)");
      return;
    }
    hasBrightness = true;
  }
  if (!o["rotation"].isNull()) {
    if (!o["rotation"].is<int>()) {
      sendError(400, "rotation must be integer 0..3");
      return;
    }
    rotationVal = o["rotation"].as<int>();
    if (rotationVal < 0 || rotationVal > 3) {
      sendError(400, "rotation out of range (0..3)");
      return;
    }
    hasRotation = true;
  }
  if (!o["mirror_x"].isNull()) {
    if (!o["mirror_x"].is<bool>()) {
      sendError(400, "mirror_x must be boolean");
      return;
    }
    mirrorXVal = o["mirror_x"].as<bool>();
    hasMirrorX = true;
  }
  if (!o["mirror_y"].isNull()) {
    if (!o["mirror_y"].is<bool>()) {
      sendError(400, "mirror_y must be boolean");
      return;
    }
    mirrorYVal = o["mirror_y"].as<bool>();
    hasMirrorY = true;
  }
  if (!o["test_pattern"].isNull()) {
    if (!o["test_pattern"].is<bool>()) {
      sendError(400, "test_pattern must be boolean");
      return;
    }
    testPattern = o["test_pattern"].as<bool>();
  }

  if (hasBrightness) display_mod::setBrightness((uint8_t)brightnessVal);
  if (hasRotation) display_mod::setRotation((uint8_t)rotationVal);
  if (hasMirrorX || hasMirrorY) {
    display_mod::setMirror(hasMirrorX ? mirrorXVal : display_mod::mirrorX(),
                           hasMirrorY ? mirrorYVal : display_mod::mirrorY());
  }
  if (testPattern) display_mod::drawTestPattern();  // разово, не сохраняется

  JsonDocument out;
  fillDisplay(out.to<JsonObject>());
  sendJson(200, out);
}

// ---------------------------------------------------------------- wifi

void handleWifiSaved() {
  JsonDocument d;
  JsonArray arr = d.to<JsonArray>();
  String cur = wifi_mgr::connected() ? wifi_mgr::ssid() : String();
  std::vector<WifiSavedNet> nets = wifi_mgr::saved();
  for (size_t i = 0; i < nets.size(); i++) {
    JsonObject o = arr.add<JsonObject>();
    o["ssid"] = nets[i].ssid;
    o["active"] = (nets[i].ssid == cur);
  }
  sendJson(200, d);
}

void handleWifiScan() {
  if (wifi_mgr::candidateState() == CandidateState::CONNECTING) {
    sendError(409, "busy: connecting to candidate network");
    return;
  }
  ScanState st = wifi_mgr::scanState();
  if (st == ScanState::RUNNING) {
    sendState(202, "running");
    return;
  }
  if (st == ScanState::DONE) {
    JsonDocument d;
    JsonArray arr = d.to<JsonArray>();
    const std::vector<WifiScanItem>& items = wifi_mgr::scanResults();
    for (size_t i = 0; i < items.size(); i++) {
      JsonObject o = arr.add<JsonObject>();
      o["ssid"] = items[i].ssid;
      o["rssi"] = items[i].rssi;
      o["secure"] = items[i].secure;
    }
    sendJson(200, d);
    wifi_mgr::resetScanState();  // следующий GET /api/wifi/scan запустит новый скан
    return;
  }
  if (wifi_mgr::startScan()) {
    sendState(202, "running");
  } else {
    sendError(409, "scan could not be started");
  }
}

void handleWifiPost() {
  if (!requireAuth()) return;
  JsonDocument d;
  String err;
  if (!readJsonBody(d, err)) {
    sendError(400, err.c_str());
    return;
  }
  JsonObjectConst o = d.as<JsonObjectConst>();
  if (!o["ssid"].is<const char*>()) {
    sendError(400, "ssid required");
    return;
  }
  String ssid = o["ssid"].as<const char*>();
  if (ssid.length() == 0 || ssid.length() > 32) {
    sendError(400, "ssid must be 1..32 chars");
    return;
  }
  String password;
  if (!o["password"].isNull()) {
    if (!o["password"].is<const char*>()) {
      sendError(400, "password must be string");
      return;
    }
    password = o["password"].as<const char*>();
    if (password.length() > 0 && (password.length() < 8 || password.length() > 63)) {
      sendError(400, "password must be empty or 8..63 chars");
      return;
    }
  }
  if (wifi_mgr::candidateState() == CandidateState::CONNECTING) {
    sendError(409, "busy: connection attempt in progress");
    return;
  }
  if (!wifi_mgr::startCandidate(ssid, password)) {
    sendError(409, "could not start connection attempt");
    return;
  }
  sendState(202, "connecting");
}

void handleWifiDelete() {
  if (!requireAuth()) return;
  JsonDocument d;
  String err;
  if (!readJsonBody(d, err)) {
    sendError(400, err.c_str());
    return;
  }
  JsonObjectConst o = d.as<JsonObjectConst>();
  if (!o["ssid"].is<const char*>()) {
    sendError(400, "ssid required");
    return;
  }
  String ssid = o["ssid"].as<const char*>();
  if (!wifi_mgr::deleteSaved(ssid)) {
    sendError(404, "ssid not found");
    return;
  }
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
}

// ---------------------------------------------------------------- mqtt

void handleMqttGet() {
  JsonDocument d;
  mqtt_mod::fillPublicJson(d.to<JsonObject>());
  sendJson(200, d);
}

void handleMqttPost() {
  if (!requireAuth()) return;
  JsonDocument d;
  String err;
  if (!readJsonBody(d, err)) {
    sendError(400, err.c_str());
    return;
  }
  if (!mqtt_mod::applyJson(d.as<JsonObjectConst>(), err)) {
    sendError(400, err.c_str());
    return;
  }
  logs::add("API: настройки MQTT обновлены");
  handleMqttGet();
}

void handleMqttTest() {
  if (!requireAuth()) return;
  JsonDocument cur;
  mqtt_mod::fillPublicJson(cur.to<JsonObject>());
  const char* host = cur["host"] | "";
  if (host[0] == '\0') {
    sendError(400, "host is empty");
    return;
  }
  if (strcmp(cur["test_state"] | "", "testing") == 0 || !mqtt_mod::startTest()) {
    sendError(409, "test already running");
    return;
  }
  JsonDocument out;
  mqtt_mod::fillPublicJson(out.to<JsonObject>());
  sendJson(202, out);
}

// ---------------------------------------------------------------- logs / export

void handleLogs() {
  JsonDocument d;
  JsonArray arr = d["lines"].to<JsonArray>();
  size_t n = logs::count();
  for (size_t i = 0; i < n; i++) arr.add(logs::line(i));
  sendJson(200, d);
}

void handleExport() {
  JsonDocument d;
  JsonObject root = d.to<JsonObject>();
  root["schema_version"] = START_SCHEMA_VERSION;
  fillConfig(root);

  JsonObject disp = root["display"].to<JsonObject>();
  disp["brightness"] = display_mod::brightness();
  disp["rotation"] = display_mod::rotation();
  disp["mirror_x"] = display_mod::mirrorX();
  disp["mirror_y"] = display_mod::mirrorY();

  JsonDocument mq;
  mqtt_mod::fillPublicJson(mq.to<JsonObject>());
  JsonObject m = root["mqtt"].to<JsonObject>();
  m["enabled"] = mq["enabled"];
  m["host"] = mq["host"];
  m["port"] = mq["port"];
  m["user"] = mq["user"];
  m["topic_prefix"] = mq["topic_prefix"];  // пароля в экспорте нет

  JsonArray w = root["wifi"].to<JsonArray>();
  std::vector<WifiSavedNet> nets = wifi_mgr::saved();
  for (size_t i = 0; i < nets.size(); i++) {
    JsonObject o = w.add<JsonObject>();
    o["ssid"] = nets[i].ssid;  // только SSID, без пароля
  }

  String out;
  serializeJsonPretty(d, out);
  server.sendHeader("Content-Disposition", "attachment; filename=\"config.json\"");
  server.send(200, "application/json; charset=utf-8", out);
}

// ---------------------------------------------------------------- import

bool parseImportFields(const JsonObjectConst& root, Config& c, String& err) {
  return parseConfigFields(root, c, err);
}

void handleImport() {
  if (!requireAuth()) return;
  const String& raw = server.arg("plain");
  if (!server.hasArg("plain") || raw.length() == 0) {
    sendError(400, "body must be JSON");
    return;
  }
  if (raw.length() > 4096) {
    sendError(400, "body too large");
    return;
  }
  JsonDocument d;
  if (deserializeJson(d, raw) != DeserializationError::Ok || !d.is<JsonObject>()) {
    sendError(400, "invalid JSON object");
    return;
  }
  JsonObjectConst root = d.as<JsonObjectConst>();

  // --- 1) Валидация всего документа ДО любой записи в NVS ---
  if (!root["schema_version"].is<int>()) {
    sendError(400, "schema_version required (integer)");
    return;
  }
  if (root["schema_version"].as<int>() != START_SCHEMA_VERSION) {
    sendError(400, "unsupported schema_version");
    return;
  }

  String err;
  Config c = loadConfig();
  if (!parseImportFields(root, c, err)) {
    sendError(400, err.c_str());
    return;
  }

  bool hasDisplay = false;
  int brightnessVal = 0, rotationVal = 0;
  bool mirrorXVal = false, mirrorYVal = false;
  if (!root["display"].isNull()) {
    JsonObjectConst o = root["display"].as<JsonObjectConst>();
    if (o.isNull()) {
      sendError(400, "display must be an object");
      return;
    }
    hasDisplay = true;
    brightnessVal = display_mod::brightness();
    rotationVal = display_mod::rotation();
    mirrorXVal = display_mod::mirrorX();
    mirrorYVal = display_mod::mirrorY();
    if (!o["brightness"].isNull()) {
      if (!o["brightness"].is<int>() || o["brightness"].as<int>() < 0 || o["brightness"].as<int>() > 100) {
        sendError(400, "display.brightness must be integer 0..100");
        return;
      }
      brightnessVal = o["brightness"].as<int>();
    }
    if (!o["rotation"].isNull()) {
      if (!o["rotation"].is<int>() || o["rotation"].as<int>() < 0 || o["rotation"].as<int>() > 3) {
        sendError(400, "display.rotation must be integer 0..3");
        return;
      }
      rotationVal = o["rotation"].as<int>();
    }
    if (!o["mirror_x"].isNull()) {
      if (!o["mirror_x"].is<bool>()) {
        sendError(400, "display.mirror_x must be boolean");
        return;
      }
      mirrorXVal = o["mirror_x"].as<bool>();
    }
    if (!o["mirror_y"].isNull()) {
      if (!o["mirror_y"].is<bool>()) {
        sendError(400, "display.mirror_y must be boolean");
        return;
      }
      mirrorYVal = o["mirror_y"].as<bool>();
    }
  }

  bool hasMqtt = false;
  if (!root["mqtt"].isNull()) {
    JsonObjectConst o = root["mqtt"].as<JsonObjectConst>();
    if (o.isNull()) {
      sendError(400, "mqtt must be an object");
      return;
    }
    if (!mqtt_mod::validateJson(o, err)) {
      sendError(400, err.c_str());
      return;
    }
    hasMqtt = true;
  }

  std::vector<WifiSavedNet> importNets;
  bool hasWifi = false;
  if (!root["wifi"].isNull()) {
    JsonArrayConst arr = root["wifi"].as<JsonArrayConst>();
    if (arr.isNull()) {
      sendError(400, "wifi must be an array");
      return;
    }
    hasWifi = true;
    if (arr.size() > WIFI_MAX_SAVED) {
      sendError(400, "too many wifi entries");
      return;
    }
    for (size_t i = 0; i < arr.size(); i++) {
      JsonObjectConst o = arr[i].as<JsonObjectConst>();
      if (o.isNull() || !o["ssid"].is<const char*>()) {
        sendError(400, "wifi entries must be objects with string ssid");
        return;
      }
      String ss = o["ssid"].as<const char*>();
      if (ss.length() == 0 || ss.length() > 32) {
        sendError(400, "wifi.ssid must be 1..32 chars");
        return;
      }
      WifiSavedNet n;
      n.ssid = ss;  // пароля в экспорте нет — существующий пароль сохранится
      importNets.push_back(n);
    }
  }

  // --- 2) Применение (все проверки пройдены) ---
  applyConfig(c);
  if (hasDisplay) {
    display_mod::setBrightness((uint8_t)brightnessVal);
    display_mod::setRotation((uint8_t)rotationVal);
    display_mod::setMirror(mirrorXVal, mirrorYVal);
  }
  if (hasMqtt) mqtt_mod::applyJson(root["mqtt"].as<JsonObjectConst>(), err);
  if (hasWifi) wifi_mgr::importSaved(importNets);

  logs::add("API: config.json импортирован");
  JsonDocument out;
  out["ok"] = true;
  sendJson(200, out);
}

// ---------------------------------------------------------------- OTA

bool s_otaAuthFail = false;
bool s_otaRejected = false;
bool s_otaOk = false;
String s_otaErr;

void handleOtaUpload() {
  HTTPUpload& up = server.upload();

  if (up.status == UPLOAD_FILE_START) {
    s_otaOk = false;
    s_otaRejected = false;
    s_otaAuthFail = false;
    s_otaErr = "";
    if (!authValid()) {
      s_otaAuthFail = true;
      s_otaRejected = true;
      return;
    }
    String fn = up.filename ? String(up.filename) : String();
    fn.toLowerCase();
    if (!fn.endsWith(".bin")) {
      s_otaErr = "firmware must be a .bin file";
      s_otaRejected = true;
      return;
    }
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      s_otaErr = String("Update.begin: ") + Update.errorString();
      s_otaRejected = true;
      return;
    }
    logs::add("OTA: приём прошивки %s (%u байт)", up.filename ? up.filename : "?", (unsigned)up.totalSize);
  } else if (up.status == UPLOAD_FILE_WRITE) {
    if (s_otaRejected) return;
    if (Update.write(up.buf, up.currentSize) != up.currentSize) {
      s_otaErr = String("Update.write: ") + Update.errorString();
      s_otaRejected = true;
      Update.abort();
    }
  } else if (up.status == UPLOAD_FILE_END) {
    if (s_otaRejected) return;
    if (Update.end(true)) {
      s_otaOk = true;
    } else {
      s_otaErr = String("Update.end: ") + Update.errorString();
      s_otaRejected = true;
    }
  } else if (up.status == UPLOAD_FILE_ABORTED) {
    if (!s_otaRejected) {
      Update.abort();
      s_otaErr = "upload aborted";
      s_otaRejected = true;
    }
  }
}

void handleOtaFinish() {
  if (s_otaAuthFail) {
    server.requestAuthentication(BASIC_AUTH, "START", "Auth required");
    return;
  }
  JsonDocument d;
  if (s_otaOk) {
    logs::add("OTA: прошивка записана, ожидается перезагрузка");
    d["ok"] = true;
    d["reboot_required"] = true;
    sendJson(200, d);
  } else {
    d["error"] = s_otaErr.length() ? s_otaErr : String("ota failed");
    sendJson(500, d);
  }
}

// ---------------------------------------------------------------- reboot

void handleReboot() {
  if (!requireAuth()) return;
  JsonDocument d;
  d["ok"] = true;
  sendJson(202, d);
  logs::add("API: перезагрузка по запросу");
  sys::requestReboot(300);
}

void handleFactoryReset() {
  if (!requireAuth()) return;
  JsonDocument d;
  d["ok"] = true;
  sendJson(202, d);
  logs::add("API: factory reset по запросу");
  sys::requestFactoryReset();
}

// ---------------------------------------------------------------- static

void handleStatic() {
  String uri = server.uri();
  for (size_t i = 0; i < WEB_ASSETS_COUNT; i++) {
    if (uri != WEB_ASSETS[i].path) continue;

    server.sendHeader("ETag", s_etag);
    server.sendHeader("Cache-Control", "no-cache");
    if (server.header("If-None-Match") == s_etag) {
      server.send(304);
      return;
    }
    server.sendHeader("Content-Encoding", "gzip");
    server.send_P(200, WEB_ASSETS[i].mime, (const char*)WEB_ASSETS[i].data, WEB_ASSETS[i].len);
    return;
  }
  sendError(404, "not found");
}

void handleNotFound() { sendError(404, "not found"); }

}  // namespace

// ---------------------------------------------------------------- public

namespace web_server {

void begin() {
  snprintf(s_etag, sizeof(s_etag), "\"%s\"", START_VERSION);

  // WebServer по умолчанию разбирает только Authorization; без этого If-None-Match
  // всегда пуст и 304 на повторный запрос ассета не выдаётся.
  static const char* conditionalHeaders[] = {"If-None-Match"};
  server.collectHeaders(conditionalHeaders, 1);

  for (size_t i = 0; i < WEB_ASSETS_COUNT; i++) server.on(WEB_ASSETS[i].path, HTTP_GET, handleStatic);

  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/modules", HTTP_GET, handleModules);
  server.on("/api/config", HTTP_GET, handleConfigGet);
  server.on("/api/config", HTTP_POST, handleConfigPost);
  server.on("/api/wifi/saved", HTTP_GET, handleWifiSaved);
  server.on("/api/wifi/scan", HTTP_GET, handleWifiScan);
  server.on("/api/wifi", HTTP_POST, handleWifiPost);
  server.on("/api/wifi/delete", HTTP_POST, handleWifiDelete);
  server.on("/api/display", HTTP_GET, handleDisplayGet);
  server.on("/api/display", HTTP_POST, handleDisplayPost);
  server.on("/api/mqtt", HTTP_GET, handleMqttGet);
  server.on("/api/mqtt", HTTP_POST, handleMqttPost);
  server.on("/api/mqtt/test", HTTP_POST, handleMqttTest);
  server.on("/api/logs", HTTP_GET, handleLogs);
  server.on("/api/export", HTTP_GET, handleExport);
  server.on("/api/import", HTTP_POST, handleImport);
  server.on("/api/ota", HTTP_POST, handleOtaFinish, handleOtaUpload);
  server.on("/api/reboot", HTTP_POST, handleReboot);
  server.on("/api/factory-reset", HTTP_POST, handleFactoryReset);
  server.onNotFound(handleNotFound);

  server.begin();
  logs::add("HTTP: сервер запущен, порт 80");
}

void loop() { server.handleClient(); }

}  // namespace web_server
