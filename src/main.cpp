#include <Arduino.h>
#include <string.h>
#include <WiFi.h>
#include <ArduinoOTA.h>
#include <Preferences.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <Update.h>
#include "project_config.h"
#include "start_events.h"
#include "start_wifi_service.h"

AsyncWebServer server(START_HTTP_PORT);
Preferences prefs;
unsigned long lastWifiAttempt = 0;
unsigned long wifiConnectStartedAt = 0;
unsigned long rebootAt = 0;
unsigned long lastApRetryAt = 0;
bool apMode = false;
bool wasWifiConnected = false;
bool arduinoOtaStarted = false;
bool pendingWifiReconnect = false;
volatile bool wifiServiceRequestPending = false;
volatile bool wifiServiceClearPending = false;
volatile bool wifiServiceApPending = false;
char wifiServiceSsid[33] = {};
char wifiServicePassword[64] = {};
portMUX_TYPE wifiServiceMux = portMUX_INITIALIZER_UNLOCKED;
bool pendingWifiScan = false;
bool wifiScanActive = false;
bool scanForConnection = false;
String lastScanJson = "";
struct SavedWifi {
  String ssid;
  String pass;
};

constexpr size_t kMaxSavedWifi = 5;
SavedWifi savedWifi[kMaxSavedWifi];
size_t savedWifiCount = 0;
String deviceName = START_DEVICE_NAME;
String wifiSsid = START_WIFI_SSID;
String wifiPassword = START_WIFI_PASSWORD;

// Browser Builder may generate this function to register enabled modules.
// Core stays independent from concrete module names and implementations.
extern void startRegisterModules() __attribute__((weak));

// Узкий thread-safe вход для модулей: запросы применяются в основном loop().
bool startWifiSaveAndConnect(const char* ssid, const char* password) {
  if (!ssid || !password) return false;
  const size_t ssidLen = strnlen(ssid, 33);
  const size_t passLen = strnlen(password, 64);
  if (ssidLen == 0 || ssidLen > 32 || passLen > 63 ||
      (passLen > 0 && passLen < 8)) return false;
  portENTER_CRITICAL(&wifiServiceMux);
  if (wifiServiceRequestPending || wifiServiceClearPending || wifiServiceApPending) {
    portEXIT_CRITICAL(&wifiServiceMux);
    return false;
  }
  memcpy(wifiServiceSsid, ssid, ssidLen + 1);
  memcpy(wifiServicePassword, password, passLen + 1);
  wifiServiceRequestPending = true;
  portEXIT_CRITICAL(&wifiServiceMux);
  return true;
}

bool startWifiStartAp() {
  portENTER_CRITICAL(&wifiServiceMux);
  if (wifiServiceRequestPending || wifiServiceClearPending || wifiServiceApPending) {
    portEXIT_CRITICAL(&wifiServiceMux);
    return false;
  }
  wifiServiceApPending = true;
  portEXIT_CRITICAL(&wifiServiceMux);
  return true;
}

bool startWifiClearAndStartAp() {
  portENTER_CRITICAL(&wifiServiceMux);
  if (wifiServiceRequestPending || wifiServiceClearPending || wifiServiceApPending) {
    portEXIT_CRITICAL(&wifiServiceMux);
    return false;
  }
  wifiServiceClearPending = true;
  portEXIT_CRITICAL(&wifiServiceMux);
  return true;
}

StartWifiState startWifiGetState() {
  switch (StartEvents::currentState()) {
    case StartEvents::State::BOOT: return StartWifiState::BOOT;
    case StartEvents::State::CONNECTING: return StartWifiState::CONNECTING;
    case StartEvents::State::AP_MODE: return StartWifiState::AP_MODE;
    case StartEvents::State::AP_STA_CONNECTING: return StartWifiState::AP_STA_CONNECTING;
    case StartEvents::State::CONNECTED: return StartWifiState::CONNECTED;
    case StartEvents::State::DISCONNECTED: return StartWifiState::DISCONNECTED;
    default: return StartWifiState::UNKNOWN;
  }
}

void loadSavedWifi() {
  savedWifiCount = 0;
  String raw = prefs.getString("wifi_list", "");
  if (raw.length() > 0) {
    JsonDocument doc;
    if (!deserializeJson(doc, raw) && doc.is<JsonArray>()) {
      for (JsonObject item : doc.as<JsonArray>()) {
        if (savedWifiCount >= kMaxSavedWifi) break;
        String s = item["ssid"] | "";
        s.trim();
        if (s.length() > 0) {
          savedWifi[savedWifiCount].ssid = s;
          savedWifi[savedWifiCount].pass = item["pass"] | "";
          savedWifiCount++;
        }
      }
    }
  }
  if (savedWifiCount == 0) {
    String oldSsid = prefs.getString("ssid", "");
    if (oldSsid.length() > 0) {
      savedWifi[0] = {oldSsid, prefs.getString("pass", "")};
      savedWifiCount = 1;
    }
  }
  if (savedWifiCount > 0) {
    wifiSsid = savedWifi[0].ssid;
    wifiPassword = savedWifi[0].pass;
  }
}

void persistSavedWifi() {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (size_t i = 0; i < savedWifiCount; ++i) {
    JsonObject item = arr.add<JsonObject>();
    item["ssid"] = savedWifi[i].ssid;
    item["pass"] = savedWifi[i].pass;
  }
  String out;
  serializeJson(doc, out);
  prefs.putString("wifi_list", out);
}

void upsertSavedWifi(const String& ssid, const String& pass) {
  int idx = -1;
  for (size_t i = 0; i < savedWifiCount; ++i) {
    if (savedWifi[i].ssid == ssid) {
      idx = static_cast<int>(i);
      break;
    }
  }
  if (idx >= 0) {
    for (int i = idx; i > 0; --i) savedWifi[i] = savedWifi[i - 1];
  } else {
    size_t limit = (savedWifiCount < kMaxSavedWifi) ? savedWifiCount : (kMaxSavedWifi - 1);
    for (size_t i = limit; i > 0; --i) savedWifi[i] = savedWifi[i - 1];
    if (savedWifiCount < kMaxSavedWifi) savedWifiCount++;
  }
  savedWifi[0] = {ssid, pass};
  wifiSsid = ssid;
  wifiPassword = pass;
  persistSavedWifi();
}

bool removeSavedWifi(const String& ssid) {
  int idx = -1;
  for (size_t i = 0; i < savedWifiCount; ++i) {
    if (savedWifi[i].ssid == ssid) {
      idx = static_cast<int>(i);
      break;
    }
  }
  if (idx < 0) return false;
  for (size_t i = static_cast<size_t>(idx); i + 1 < savedWifiCount; ++i) {
    savedWifi[i] = savedWifi[i + 1];
  }
  savedWifiCount--;
  persistSavedWifi();
  return true;
}

void scheduleReboot(unsigned long delayMs = 300) {
  rebootAt = millis() + delayMs;
}

String ipAddress() {
  return apMode ? WiFi.softAPIP().toString() : WiFi.localIP().toString();
}

String statusJson() {
  JsonDocument doc;
  doc["device"] = deviceName;
  doc["board"] = START_BOARD_NAME;
  doc["version"] = START_FIRMWARE_VERSION;
  doc["uptime_ms"] = millis();
  doc["heap_free"] = ESP.getFreeHeap();
  doc["wifi_connected"] = WiFi.status() == WL_CONNECTED;
  doc["wifi_mode"] = apMode ? "AP" : "STA";
  doc["ssid"] = apMode ? START_AP_SSID : WiFi.SSID();
  doc["ip"] = ipAddress();
  doc["rssi"] = (!apMode && WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0;
  doc["web_ota_enabled"] = true;
  doc["arduino_ota_ready"] = arduinoOtaStarted;
  doc["mqtt_enabled"] = false;
  doc["ble_enabled"] = false;
  doc["display_enabled"] = (START_ENABLE_TFT_DISPLAY != 0);
  String out;
  serializeJson(doc, out);
  return out;
}

bool requireAuth(AsyncWebServerRequest* request) {
  if (request->authenticate(START_AUTH_USER, START_AUTH_PASSWORD)) return true;
  request->requestAuthentication();
  return false;
}

void beginArduinoOta() {
  if (arduinoOtaStarted || WiFi.status() != WL_CONNECTED) return;
  ArduinoOTA.setHostname(deviceName.c_str());
  ArduinoOTA.setPassword(START_ARDUINO_OTA_PASSWORD);
  ArduinoOTA.onStart([]() { Serial.println("[OTA] ArduinoOTA update started"); });
  ArduinoOTA.onEnd([]() { Serial.println("[OTA] ArduinoOTA update complete"); });
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("[OTA] ArduinoOTA error: %u\n", static_cast<unsigned>(error));
  });
  ArduinoOTA.begin();
  arduinoOtaStarted = true;
  Serial.printf("[OTA] ArduinoOTA ready: %s\n", deviceName.c_str());
}

void startAccessPoint() {
  // Setup AP всегда работает в AP+STA: сканирование не отключает точку доступа.
  WiFi.mode(WIFI_AP_STA);
  const bool apStarted = WiFi.softAP(START_AP_SSID, START_AP_PASSWORD);
  apMode = apStarted;
  lastApRetryAt = millis();
  wifiConnectStartedAt = lastApRetryAt;

  if (apStarted) {
    const String apIp = WiFi.softAPIP().toString();
    StartEvents::emitApStarted(START_AP_SSID, START_AP_PASSWORD, apIp.c_str());
    Serial.printf("[NET] Setup AP: %s at %s\n", START_AP_SSID, apIp.c_str());
  } else {
    Serial.println("[NET] ERROR: Setup AP failed");
  }

  if (savedWifiCount > 0 && wifiSsid.length() > 0) {
    WiFi.setAutoReconnect(true);
    StartEvents::emitConnecting(wifiSsid.c_str(), apMode);
    WiFi.begin(wifiSsid.c_str(), wifiPassword.c_str());
  }
}

void beginWifiConnection(size_t index) {
  if (index >= savedWifiCount) { startAccessPoint(); return; }
  wifiSsid = savedWifi[index].ssid;
  wifiPassword = savedWifi[index].pass;
  WiFi.mode(apMode ? WIFI_AP_STA : WIFI_STA);
  WiFi.setAutoReconnect(true);
  StartEvents::emitConnecting(wifiSsid.c_str(), apMode);
  WiFi.begin(wifiSsid.c_str(), wifiPassword.c_str());
  lastWifiAttempt = millis();
  wifiConnectStartedAt = lastWifiAttempt;
  Serial.printf("[NET] Connecting to saved Wi-Fi: %s\n", wifiSsid.c_str());
}

void startWifiScan(bool forConnection) {
  if (wifiScanActive || WiFi.scanComplete() == WIFI_SCAN_RUNNING) return;
  scanForConnection = forConnection;
  WiFi.scanDelete();
  const int ret = WiFi.scanNetworks(true, true);
  Serial.printf("[SCAN] start ret=%d mode=%d\n", ret, static_cast<int>(WiFi.getMode()));
  wifiScanActive = (ret == WIFI_SCAN_RUNNING || ret >= 0);
  if (!wifiScanActive) {
    if (forConnection && savedWifiCount > 0) beginWifiConnection(0);
    else lastScanJson = "[]";
  }
}

void connectWiFi() {
  if (savedWifiCount == 0) { startAccessPoint(); return; }
  if (savedWifiCount > 1) { startWifiScan(true); return; }
  beginWifiConnection(0);
}

extern const uint8_t index_html_gz_start[] asm("_binary_data_index_html_gz_start");
extern const uint8_t index_html_gz_end[] asm("_binary_data_index_html_gz_end");
extern const uint8_t style_css_gz_start[] asm("_binary_data_style_css_gz_start");
extern const uint8_t style_css_gz_end[] asm("_binary_data_style_css_gz_end");
extern const uint8_t app_js_gz_start[] asm("_binary_data_app_js_gz_start");
extern const uint8_t app_js_gz_end[] asm("_binary_data_app_js_gz_end");

void sendGzipAsset(AsyncWebServerRequest* request, const char* contentType,
                   const uint8_t* start, const uint8_t* end) {
  const size_t len = static_cast<size_t>(end - start);
  AsyncWebServerResponse* res = request->beginResponse(200, contentType, start, len);
  res->addHeader("Content-Encoding", "gzip");
  res->addHeader("Cache-Control", "no-cache");
  request->send(res);
}

void setupRoutes() {
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!requireAuth(request)) return;
    sendGzipAsset(request, "text/html; charset=utf-8", index_html_gz_start, index_html_gz_end);
  });
  server.on("/index.html", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!requireAuth(request)) return;
    sendGzipAsset(request, "text/html; charset=utf-8", index_html_gz_start, index_html_gz_end);
  });
  server.on("/style.css", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!requireAuth(request)) return;
    sendGzipAsset(request, "text/css; charset=utf-8", style_css_gz_start, style_css_gz_end);
  });
  server.on("/app.js", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!requireAuth(request)) return;
    sendGzipAsset(request, "application/javascript; charset=utf-8", app_js_gz_start, app_js_gz_end);
  });

  server.on("/api/wifi/saved", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!requireAuth(request)) return;
    JsonDocument doc;
    JsonArray arr = doc.to<JsonArray>();
    for (size_t i = 0; i < savedWifiCount; ++i) {
      JsonObject item = arr.add<JsonObject>();
      item["ssid"] = savedWifi[i].ssid;
      item["active"] = (savedWifi[i].ssid == wifiSsid && WiFi.status() == WL_CONNECTED);
    }
    String out;
    serializeJson(doc, out);
    request->send(200, "application/json", out);
  });

  server.on("/api/wifi/delete", HTTP_POST,
    [](AsyncWebServerRequest* request) {
      if (!requireAuth(request)) return;
      request->send(400, "application/json", "{\"error\":\"missing_body\"}");
    },
    nullptr,
    [](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
      if (!requireAuth(request)) return;
      if (index != 0 || len != total) return;
      JsonDocument doc;
      if (deserializeJson(doc, data, len)) {
        request->send(400, "application/json", "{\"error\":\"invalid_json\"}");
        return;
      }
      String target = doc["ssid"] | "";
      target.trim();
      const bool ok = removeSavedWifi(target);
      request->send(ok ? 200 : 404, "application/json", ok ? "{\"ok\":true}" : "{\"error\":\"not_found\"}");
    }
  );

  server.on("/api/wifi/scan", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!requireAuth(request)) return;
    if (wifiScanActive && scanForConnection) {
      request->send(409, "application/json", "{\"error\":\"wifi_connect_scan_busy\"}");
      return;
    }
    if (wifiScanActive || pendingWifiScan) {
      request->send(202, "application/json", "{\"scanning\":true}");
      return;
    }
    if (lastScanJson.length() > 0) {
      String out = lastScanJson;
      lastScanJson = "";
      request->send(200, "application/json", out);
      return;
    }
    pendingWifiScan = true;
    request->send(202, "application/json", "{\"scanning\":true}");
  });

  server.on("/api/wifi", HTTP_POST,
    [](AsyncWebServerRequest* request) {
      if (!requireAuth(request)) return;
      request->send(400, "application/json", "{\"error\":\"missing_body\"}");
    },
    nullptr,
    [](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
      if (!requireAuth(request)) return;
      if (index != 0 || len != total) return;
      JsonDocument doc;
      if (deserializeJson(doc, data, len)) {
        request->send(400, "application/json", "{\"error\":\"invalid_json\"}");
        return;
      }
      String nextSsid = doc["ssid"] | "";
      String nextPass = doc["password"] | "";
      nextSsid.trim();
      if (nextSsid.length() == 0 || nextSsid.length() > 32) {
        request->send(400, "application/json", "{\"error\":\"invalid_ssid\"}");
        return;
      }
      upsertSavedWifi(nextSsid, nextPass);
      pendingWifiReconnect = true;
      JsonDocument resp;
      resp["ok"] = true;
      resp["ssid"] = wifiSsid;
      resp["message"] = "Saved; connecting";
      String out;
      serializeJson(resp, out);
      request->send(200, "application/json", out);
    }
  );

  server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!requireAuth(request)) return;
    request->send(200, "application/json", statusJson());
  });

  server.on("/api/config", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!requireAuth(request)) return;
    JsonDocument doc;
    doc["device_name"] = deviceName;
    doc["firmware"] = START_FIRMWARE_VERSION;
    doc["wifi_credentials_editable"] = false;
    String out;
    serializeJson(doc, out);
    request->send(200, "application/json", out);
  });

  server.on("/api/config", HTTP_POST,
    [](AsyncWebServerRequest* request) {
      if (!requireAuth(request)) return;
      request->send(400, "application/json", "{\"error\":\"missing_body\"}");
    },
    nullptr,
    [](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
      if (!requireAuth(request)) return;
      if (index != 0 || len != total) return;
      JsonDocument doc;
      if (deserializeJson(doc, data, len)) {
        request->send(400, "application/json", "{\"error\":\"invalid_json\"}");
        return;
      }
      if (doc["device_name"].is<const char*>()) {
        String nextName = doc["device_name"].as<String>();
        nextName.trim();
        if (nextName.length() > 0 && nextName.length() <= 32) {
          deviceName = nextName;
          prefs.putString("device", deviceName);
        }
      }
      JsonDocument resp;
      resp["ok"] = true;
      resp["device_name"] = deviceName;
      String out;
      serializeJson(resp, out);
      request->send(200, "application/json", out);
    }
  );

  server.on("/api/reboot", HTTP_POST, [](AsyncWebServerRequest* request) {
    if (!requireAuth(request)) return;
    request->send(202, "application/json", "{\"accepted\":true,\"message\":\"reboot scheduled\"}");
    scheduleReboot(250);
  });

  server.on("/api/ota", HTTP_POST,
    [](AsyncWebServerRequest* request) {
      if (!requireAuth(request)) return;
      const bool ok = !Update.hasError();
      request->send(ok ? 200 : 500, "application/json",
        ok ? "{\"ok\":true,\"message\":\"Update complete; rebooting\"}"
           : "{\"ok\":false,\"message\":\"Update failed\"}");
      if (ok) scheduleReboot(300);
    },
    [](AsyncWebServerRequest* request, String, size_t index, uint8_t* data, size_t len, bool final) {
      if (!requireAuth(request)) return;
      if (index == 0) {
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
      }
      if (len && Update.write(data, len) != len) Update.printError(Serial);
      if (final && !Update.end(true)) Update.printError(Serial);
    }
  );

  server.onNotFound([](AsyncWebServerRequest* request) {
    if (!requireAuth(request)) return;
    if (request->method() == HTTP_GET) {
      sendGzipAsset(request, "text/html; charset=utf-8", index_html_gz_start, index_html_gz_end);
    } else {
      request->send(404, "application/json", "{\"error\":\"not_found\"}");
    }
  });
}

void setup() {
  Serial.begin(115200);
  delay(150);
  Serial.println("\n[START] Universal ESP starter boot");
  if (startRegisterModules) startRegisterModules();
  StartEvents::emitBoot();

  prefs.begin("start", false);
  String savedName = prefs.getString("device", "");
  if (savedName.length() > 0) deviceName = savedName;
  loadSavedWifi();
  connectWiFi();

  setupRoutes();
  server.begin();
  Serial.printf("[HTTP] Server started on port %u\n", START_HTTP_PORT);
}

void loop() {
  const unsigned long now = millis();
  bool applyWifiRequest = false;
  bool clearWifiRequest = false;
  bool startApRequest = false;
  char requestedSsid[33] = {};
  char requestedPassword[64] = {};
  portENTER_CRITICAL(&wifiServiceMux);
  if (wifiServiceRequestPending) {
    memcpy(requestedSsid, wifiServiceSsid, sizeof(requestedSsid));
    memcpy(requestedPassword, wifiServicePassword, sizeof(requestedPassword));
    wifiServiceRequestPending = false;
    applyWifiRequest = true;
  }
  if (wifiServiceClearPending) {
    wifiServiceClearPending = false;
    clearWifiRequest = true;
  }
  if (wifiServiceApPending) {
    wifiServiceApPending = false;
    startApRequest = true;
  }
  portEXIT_CRITICAL(&wifiServiceMux);
  if (clearWifiRequest) {
    WiFi.disconnect(true, true);
    savedWifiCount = 0;
    wifiSsid = "";
    wifiPassword = "";
    prefs.remove("wifi_list");
    prefs.remove("ssid");
    prefs.remove("pass");
    wasWifiConnected = false;
    arduinoOtaStarted = false;
    startAccessPoint();
  } else if (startApRequest) {
    WiFi.mode(WIFI_AP_STA);
    apMode = WiFi.softAP(START_AP_SSID, START_AP_PASSWORD);
    lastApRetryAt = millis();
    if (apMode) {
      const String apIp = WiFi.softAPIP().toString();
      StartEvents::emitApStarted(START_AP_SSID, START_AP_PASSWORD, apIp.c_str());
    }
  } else if (applyWifiRequest) {
    upsertSavedWifi(String(requestedSsid), String(requestedPassword));
    pendingWifiReconnect = true;
  }
  if (rebootAt != 0 && (long)(now - rebootAt) >= 0) {
    ESP.restart();
  }
  if (WiFi.status() == WL_CONNECTED && !arduinoOtaStarted) beginArduinoOta();
  if (arduinoOtaStarted) ArduinoOTA.handle();
  if (pendingWifiReconnect) {
    pendingWifiReconnect = false;
    connectWiFi();
  }
  if (pendingWifiScan) {
    pendingWifiScan = false;
    startWifiScan(false);
  }
  if (wifiScanActive) {
    const int n = WiFi.scanComplete();
    if (n >= 0) {
      if (scanForConnection) {
        int bestSaved = -1;
        int32_t bestRssi = -1000;
        for (int i = 0; i < n; ++i) {
          const String found = WiFi.SSID(i);
          for (size_t j = 0; j < savedWifiCount; ++j) {
            if (savedWifi[j].ssid == found && WiFi.RSSI(i) > bestRssi) {
              bestRssi = WiFi.RSSI(i);
              bestSaved = static_cast<int>(j);
            }
          }
        }
        WiFi.scanDelete();
        wifiScanActive = false;
        scanForConnection = false;
        beginWifiConnection(bestSaved >= 0 ? static_cast<size_t>(bestSaved) : 0);
      } else {
        JsonDocument doc;
        JsonArray arr = doc.to<JsonArray>();
        for (int i = 0; i < n; ++i) {
          String ssid = WiFi.SSID(i);
          if (ssid.length() == 0) continue;
          JsonObject item = arr.add<JsonObject>();
          item["ssid"] = ssid;
          item["rssi"] = WiFi.RSSI(i);
          item["secure"] = (WiFi.encryptionType(i) != WIFI_AUTH_OPEN);
        }
        WiFi.scanDelete();
        serializeJson(doc, lastScanJson);
        wifiScanActive = false;
      }
    } else if (n == WIFI_SCAN_FAILED) {
      WiFi.scanDelete();
      wifiScanActive = false;
      if (scanForConnection && savedWifiCount > 0) beginWifiConnection(0);
      scanForConnection = false;
      if (lastScanJson.length() == 0) lastScanJson = "[]";
    }
  }
  const bool connectedNow = (WiFi.status() == WL_CONNECTED);
  if (connectedNow && !wasWifiConnected) {
    if (apMode) {
      WiFi.softAPdisconnect(true);
      WiFi.mode(WIFI_STA);
      apMode = false;
      Serial.println("[NET] STA connected; setup AP stopped");
    }
    wasWifiConnected = true;
    const String connectedIp = WiFi.localIP().toString();
    const String connectedSsid = WiFi.SSID();
    StartEvents::emitConnected(connectedSsid.c_str(), connectedIp.c_str());
  } else if (!connectedNow && wasWifiConnected) {
    wasWifiConnected = false;
    StartEvents::emitDisconnected(wifiSsid.c_str());
  }
  if (!apMode && WiFi.status() != WL_CONNECTED &&
      (now - wifiConnectStartedAt) >= 30000UL) {
    startAccessPoint();
  }
  if (apMode && savedWifiCount > 0 && !wifiScanActive &&
      (now - lastApRetryAt) >= START_WIFI_RETRY_MS) {
    lastApRetryAt = now;
    startWifiScan(true);
  }
  if (!apMode && WiFi.status() != WL_CONNECTED &&
      now - lastWifiAttempt >= START_WIFI_RETRY_MS) {
    lastWifiAttempt = now;
    StartEvents::emitConnecting(wifiSsid.c_str(), apMode);
    WiFi.reconnect();
  }
  delay(5);
}
