#include <Arduino.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <esp_idf_version.h>
#include <string.h>
#include <WiFi.h>
#include <WiFiClient.h>
#include <DNSServer.h>
#include <ArduinoOTA.h>
#include <Preferences.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ArduinoJson.h>
#include <Update.h>
#include "project_config.h"
#include "start_events.h"
#include "start_wifi_service.h"
#include "../modules/tft_display/tft_module.h"

AsyncWebServer server(START_HTTP_PORT);
Preferences prefs;
DNSServer dnsServer;
bool dnsActive=false;
bool candidateWifiActive=false;
String candidateWifiSsid,candidateWifiPassword;
unsigned long candidateWifiStartedAt=0;
unsigned long candidateWifiSuccessAt=0;
bool lastCandidateFailed=false,lastCandidateSucceeded=false;
bool internetChecked=false,internetConnected=false;
unsigned long lastInternetProbeAt=0;
unsigned long lastWifiAttempt = 0;
unsigned long wifiConnectStartedAt = 0;
unsigned long rebootAt = 0;
unsigned long lastApRetryAt = 0;
bool apMode = false;
bool wasWifiConnected = false;
bool arduinoOtaStarted = false;
bool recoveryMode = false;
bool bootMarkedOk = false;
bool taskWatchdogReady = false;
bool taskWatchdogUsingExistingConfig = false;
uint8_t badBootCount = 0;
unsigned long bootOkAt = 0;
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

void clearBootGuard() {
  Preferences bootPrefs;
  if (!bootPrefs.begin("start_boot", false)) return;
  bootPrefs.putUChar("bad", 0);
  bootPrefs.putBool("pending", false);
  bootPrefs.putBool("recovery", false);
  bootPrefs.end();
  badBootCount = 0;
}

void beginBootGuard() {
  Preferences bootPrefs;
  if (!bootPrefs.begin("start_boot", false)) {
    Serial.println("[BOOT] WARNING: boot guard storage unavailable");
    return;
  }
  bootOkAt = millis() + 60000UL;
  const bool previousPending = bootPrefs.getBool("pending", false);
  const bool recoveryLatched = bootPrefs.getBool("recovery", false);
  uint8_t failures = bootPrefs.getUChar("bad", 0);
  const esp_reset_reason_t reason = esp_reset_reason();
  const bool crashReset = reason == ESP_RST_PANIC ||
                          reason == ESP_RST_INT_WDT ||
                          reason == ESP_RST_TASK_WDT ||
                          reason == ESP_RST_WDT ||
                          reason == ESP_RST_BROWNOUT;
  if (recoveryLatched) {
    failures = 3;
  } else if (previousPending && crashReset) {
    if (failures < 3) ++failures;
  } else if (!previousPending || !crashReset) {
    failures = 0;
  }
  badBootCount = failures;
  recoveryMode = recoveryLatched || failures >= 3;
  bootPrefs.putUChar("bad", failures);
  bootPrefs.putBool("pending", true);
  bootPrefs.putBool("recovery", recoveryMode);
  bootPrefs.end();
  Serial.printf("[BOOT] reset=%d crash_count=%u recovery=%s\n",
                static_cast<int>(reason), failures, recoveryMode ? "yes" : "no");
}


void beginTaskWatchdog() {
#if ESP_IDF_VERSION_MAJOR >= 5
  esp_task_wdt_config_t config{};
  config.timeout_ms = 30000;
  config.idle_core_mask = (1U << portNUM_PROCESSORS) - 1U;
  config.trigger_panic = true;
  esp_err_t result = esp_task_wdt_init(&config);
  if (result == ESP_ERR_INVALID_STATE) result = esp_task_wdt_reconfigure(&config);
#else
  esp_err_t result = esp_task_wdt_init(30, true);
  if (result == ESP_ERR_INVALID_STATE) {
    // ESP-IDF 4.x has no runtime reconfigure API; retain the SDK timeout.
    taskWatchdogUsingExistingConfig = true;
    result = ESP_OK;
  }
#endif
  if (result == ESP_OK) {
    const esp_err_t addResult = esp_task_wdt_add(NULL);
    taskWatchdogReady = (addResult == ESP_OK || addResult == ESP_ERR_INVALID_STATE);
  }
#if ESP_IDF_VERSION_MAJOR >= 5
  Serial.printf("[WDT] task watchdog %s (30 s)\n", taskWatchdogReady ? "active" : "unavailable");
#else
  Serial.printf("[WDT] task watchdog %s (%s)\n", taskWatchdogReady ? "active" : "unavailable",
                taskWatchdogUsingExistingConfig ? "SDK-configured timeout" : "30 s");
#endif
}

void feedTaskWatchdog() {
  if (taskWatchdogReady) esp_task_wdt_reset();
}

void markBootHealthy() {
  if (bootMarkedOk || recoveryMode) return;
  Preferences bootPrefs;
  if (!bootPrefs.begin("start_boot", false)) return;
  bootPrefs.putUChar("bad", 0);
  bootPrefs.putBool("pending", false);
  bootPrefs.putBool("recovery", false);
  bootPrefs.end();
  badBootCount = 0;
  bootMarkedOk = true;
  Serial.println("[BOOT] Stable boot confirmed");
}
SavedWifi savedWifi[kMaxSavedWifi];
size_t savedWifiCount = 0;
String deviceName = START_DEVICE_NAME;
String wifiSsid = START_WIFI_SSID;
String wifiPassword = START_WIFI_PASSWORD;
uint8_t displayBrightness = 255;
uint8_t displayRotation = 1;

// Browser Builder may generate this function to register enabled modules.
// Core stays independent from concrete module names and implementations.
extern void startRegisterModules() __attribute__((weak));
extern void startRegisterRecoveryModules() __attribute__((weak));

// Узкий thread-safe вход для модулей: запросы применяются в основном loop().
bool startWifiSaveAndConnect(const char* ssid, const char* password) {
  if (recoveryMode || !ssid || !password) return false;
  const size_t ssidLen = strnlen(ssid, 33);
  const size_t passLen = strnlen(password, 64);
  if (ssidLen == 0 || ssidLen > 32 || passLen > 63 ||
      (passLen > 0 && passLen < 8)) return false;
  portENTER_CRITICAL(&wifiServiceMux);
  if (candidateWifiActive || wifiServiceRequestPending || wifiServiceClearPending || wifiServiceApPending) {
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
  if (candidateWifiActive || wifiServiceRequestPending || wifiServiceClearPending || wifiServiceApPending) {
    portEXIT_CRITICAL(&wifiServiceMux);
    return false;
  }
  wifiServiceApPending = true;
  portEXIT_CRITICAL(&wifiServiceMux);
  return true;
}

bool startWifiClearAndStartAp() {
  portENTER_CRITICAL(&wifiServiceMux);
  if (candidateWifiActive || wifiServiceRequestPending || wifiServiceClearPending || wifiServiceApPending) {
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
  doc["recovery_mode"] = recoveryMode;
  doc["boot_failures"] = badBootCount;
  doc["wifi_mode"] = apMode ? (WiFi.status() == WL_CONNECTED ? "AP+STA" : "SETUP_AP") : "STA";
  doc["setup_mode"] = apMode;
  doc["internet_checked"] = internetChecked;
  doc["internet_connected"] = internetConnected;
  doc["internet_state"] = !internetChecked ? "unknown" : (internetConnected ? "online" : "local_only");
  doc["wifi_candidate_state"] = candidateWifiActive ? "connecting" : (lastCandidateFailed ? "failed" : (lastCandidateSucceeded ? "connected" : "idle"));
  doc["ssid"] = apMode ? START_AP_SSID : WiFi.SSID();
  doc["ip"] = ipAddress();
  doc["rssi"] = (!apMode && WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0;
  doc["web_ota_enabled"] = true;
  doc["arduino_ota_ready"] = arduinoOtaStarted;
  doc["mqtt_enabled"] = false;
  doc["ble_enabled"] = false;
  doc["display_enabled"] = (START_ENABLE_TFT_DISPLAY != 0);
  doc["display_brightness"] = displayBrightness;
  doc["display_rotation"] = displayRotation;
  doc["heap_min"] = ESP.getMinFreeHeap();
  doc["chip_model"] = ESP.getChipModel();
  doc["chip_revision"] = ESP.getChipRevision();
  doc["flash_size"] = ESP.getFlashChipSize();
  String out;
  serializeJson(doc, out);
  return out;
}

// В отладочной версии START авторизация временно отключена.
bool debugAccessAllowed(AsyncWebServerRequest* request) {
  (void)request;
  return true;
}

void beginArduinoOta() {
  if (arduinoOtaStarted || WiFi.status() != WL_CONNECTED) return;
  ArduinoOTA.setHostname(deviceName.c_str());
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
  // DEBUG: открытая точка настройки без WPA2-пароля.
  // Использовать только для локальной отладки, не в публичных сетях.
  WiFi.mode(WIFI_AP_STA);
  const bool apStarted = WiFi.softAP(START_AP_SSID);
  apMode = apStarted;
  lastApRetryAt = millis();
  wifiConnectStartedAt = lastApRetryAt;

  if (apStarted) {
    const String apIp = WiFi.softAPIP().toString();
    StartEvents::emitApStarted(START_AP_SSID, "", apIp.c_str());
    Serial.println("[NET] Setup AP: OPEN (no password)");
    if(!dnsActive) dnsActive=dnsServer.start(53,"*",WiFi.softAPIP());
    Serial.printf("[NET] Setup AP: %s at %s\n", START_AP_SSID, apIp.c_str());
  } else {
    Serial.println("[NET] ERROR: Setup AP failed");
  }

  if (!recoveryMode && savedWifiCount > 0 && wifiSsid.length() > 0 && !candidateWifiActive) {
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
  if (recoveryMode || savedWifiCount == 0) { startAccessPoint(); return; }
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


static const char kRecoveryPage[] PROGMEM = R"RECOVERY(
<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>START Recovery</title><style>
*{box-sizing:border-box}body{margin:0;padding:22px;background:#0b111a;color:#edf4ff;font:16px system-ui}main{max-width:520px;margin:7vh auto;padding:24px;border:1px solid #624b36;border-radius:18px;background:#151f2d}h1{margin-top:0}p{color:#bdc9d8;line-height:1.5}input,button{width:100%;padding:13px;margin-top:12px;border-radius:10px;border:1px solid #35485f;background:#0d1622;color:#fff;font:inherit}button{background:#38bdf8;color:#07111b;border:0;font-weight:700}button.secondary{background:#344256;color:#fff}#status{margin-top:16px;white-space:pre-wrap}
</style><main><h1>START / Recovery Mode</h1>
<p>Обнаружена серия аварийных перезапусков. Обычные модули временно отключены. Можно загрузить исправленную прошивку или попробовать обычный запуск.</p>
<form id="ota" action="/api/ota" method="post" enctype="multipart/form-data"><input type="file" name="firmware" accept=".bin" required><button type="submit">Загрузить прошивку</button></form>
<form action="/api/recovery/retry" method="post"><button class="secondary" type="submit">Сбросить счётчик и попробовать обычный запуск</button></form>
<div id="status">Устройство ожидает действия.</div>
<script>
document.getElementById('ota').addEventListener('submit',e=>{const f=e.target.querySelector('input[type=file]');if(!f.files.length){e.preventDefault();return}document.getElementById('status').textContent='Загрузка прошивки… Не отключайте питание.'});
</script></main></html>)RECOVERY";

static const char kSetupPage[] PROGMEM = R"STARTPAGE(
<!doctype html><html lang="ru"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>START Wi-Fi Setup</title><style>
*{box-sizing:border-box}body{margin:0;padding:22px;background:#0b111a;color:#edf4ff;font:16px system-ui}main{max-width:500px;margin:7vh auto;padding:24px;border:1px solid #2b3a4d;border-radius:18px;background:#151f2d}h1{margin:0 0 8px;font-size:25px}p{color:#adbbcc;line-height:1.5}label{display:block;margin:16px 0 6px;color:#c3d0df}input,button,select{width:100%;padding:13px;border-radius:10px;border:1px solid #35485f;background:#0d1622;color:#fff;font:inherit}button{margin-top:12px;background:#38bdf8;color:#07111b;border:0;font-weight:700}#status{margin-top:18px;color:#c4d3e5;white-space:pre-wrap}
</style><main><h1>START / Настройка Wi-Fi</h1>
<p>Новые данные сохранятся только после успешного подключения. При ошибке прежние настройки останутся.</p>
<button id="scan">Найти сети Wi-Fi</button><label>SSID</label><input id="ssid" maxlength="32" autocomplete="off" placeholder="Имя сети">
<label>Пароль Wi-Fi</label><input id="pass" type="password" maxlength="63" autocomplete="new-password" placeholder="Пароль сети">
<button id="connect">Проверить и подключить</button><div id="status">Ожидание настройки…</div>
<script>
const $=id=>document.getElementById(id),status=$('status');
$('scan').onclick=async()=>{status.textContent='Сканирование…';try{let a=null;for(let i=0;i<18;i++){let r=await fetch('/api/setup/scan');if(r.status===202){await new Promise(x=>setTimeout(x,500));continue}if(!r.ok)throw Error(r.status);a=await r.json();if(Array.isArray(a))break;await new Promise(x=>setTimeout(x,500))}if(!Array.isArray(a))throw Error('timeout');let old=$('networks');if(old)old.remove();let sel=document.createElement('select');sel.id='networks';sel.innerHTML='<option value="">Выберите сеть</option>'+a.map(n=>'<option>'+String(n.ssid).replace(/[&<>]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;'}[c]))+'</option>').join('');$('ssid').before(sel);sel.onchange=()=>{$('ssid').value=sel.value};status.textContent='Найдено сетей: '+a.length}catch(e){status.textContent='Ошибка сканирования: '+e.message}};
$('connect').onclick=async()=>{let ssid=$('ssid').value.trim(),password=$('pass').value;if(!ssid)return status.textContent='Введите SSID';try{let r=await fetch('/api/setup/connect',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({ssid,password})}),d=await r.json();if(!r.ok)throw Error(d.error||r.status);status.textContent='Проверяю подключение…';for(let i=0;i<35;i++){await new Promise(x=>setTimeout(x,1000));let q=await(await fetch('/api/setup/status')).json();if(q.candidate_state==='connected'){status.textContent='Подключено. Настройки сохранены; точка настройки отключается.';return}if(q.candidate_state==='failed'){status.textContent='Не удалось подключиться. Старые настройки сохранены. Проверьте пароль.';return}}status.textContent='Проверка ещё продолжается.'}catch(e){status.textContent='Ошибка: '+e.message}};
</script></main></html>)STARTPAGE";

bool isSetupApClient(AsyncWebServerRequest* request) {
  if (!request || !request->client() || !apMode) return false;
  const IPAddress remoteIp = request->client()->remoteIP();
  const IPAddress localIp = request->client()->localIP();
  const IPAddress apIp = WiFi.softAPIP();
  const IPAddress subnet = WiFi.softAPSubnetMask();
  if (apIp == IPAddress(0, 0, 0, 0) || remoteIp == IPAddress(0, 0, 0, 0) ||
      localIp != apIp) return false;
  for (uint8_t i = 0; i < 4; ++i) {
    if ((remoteIp[i] & subnet[i]) != (apIp[i] & subnet[i])) return false;
  }
  return true;
}

void setupRoutes() {
  server.on("/recovery", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!recoveryMode) { request->redirect("/"); return; }
    if (!debugAccessAllowed(request)) return;
    request->send_P(200, "text/html; charset=utf-8", kRecoveryPage);
  });
  server.on("/api/recovery/retry", HTTP_POST, [](AsyncWebServerRequest* request) {
    if (!recoveryMode) { request->send(404); return; }
    if (!debugAccessAllowed(request)) return;
    clearBootGuard();
    request->send(202, "application/json", R"({"accepted":true,"message":"normal boot retry scheduled"})");
    scheduleReboot(300);
  });
  server.on("/setup", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!isSetupApClient(request)) { request->send(403, "text/plain", "Setup AP only"); return; }
    if (recoveryMode) { request->redirect("/recovery"); return; }
    request->send_P(200, "text/html; charset=utf-8", kSetupPage);
  });
  server.on("/api/setup/status", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!isSetupApClient(request)) { request->send(403, "application/json", R"({"error":"setup_ap_only"})"); return; }
    JsonDocument d;
    d["candidate_state"] = candidateWifiActive ? "connecting" :
        (lastCandidateFailed ? "failed" : (lastCandidateSucceeded ? "connected" : "idle"));
    String out; serializeJson(d, out); request->send(200, "application/json", out);
  });
  server.on("/api/setup/scan", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!isSetupApClient(request)) { request->send(403, "application/json", R"({"error":"setup_ap_only"})"); return; }
    if (recoveryMode) { request->send(403, "application/json", R"([])"); return; }
    if (wifiScanActive || pendingWifiScan) {
      request->send(202, "application/json", R"({"scanning":true})"); return;
    }
    if (lastScanJson.length()) {
      String out = lastScanJson; lastScanJson = "";
      request->send(200, "application/json", out); return;
    }
    pendingWifiScan = true;
    request->send(202, "application/json", R"({"scanning":true})");
  });
  server.on("/api/setup/connect", HTTP_POST,
    [](AsyncWebServerRequest* request) {
      if (!isSetupApClient(request)) { request->send(403, "application/json", R"({"error":"setup_ap_only"})"); return; }
      if (request->contentLength() == 0) {
        request->send(400, "application/json", R"({"error":"missing_body"})");
      }
    }, nullptr,
    [](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
      if (!isSetupApClient(request) || recoveryMode) {
        request->send(403, "application/json", R"({"error":"setup_ap_only"})"); return;
      }
      if (index != 0 || len != total || total > 512) return;
      JsonDocument d;
      if (deserializeJson(d, data, len)) {
        request->send(400, "application/json", R"({"error":"invalid_json"})"); return;
      }
      String ssid = d["ssid"] | "";
      String pass = d["password"] | "";
      ssid.trim();
      if (!ssid.length() || ssid.length() > 32 || pass.length() > 63 ||
          (pass.length() > 0 && pass.length() < 8)) {
        request->send(400, "application/json", R"({"error":"invalid_credentials"})"); return;
      }
      if (!startWifiSaveAndConnect(ssid.c_str(), pass.c_str())) {
        request->send(409, "application/json", R"({"error":"busy"})"); return;
      }
      request->send(202, "application/json", R"({"ok":true})");
    });
  server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (recoveryMode) { request->redirect("/recovery"); return; }
    if(apMode){request->redirect("/setup");return;}
    if (!debugAccessAllowed(request)) return;
    sendGzipAsset(request, "text/html; charset=utf-8", index_html_gz_start, index_html_gz_end);
  });
  server.on("/index.html", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!debugAccessAllowed(request)) return;
    sendGzipAsset(request, "text/html; charset=utf-8", index_html_gz_start, index_html_gz_end);
  });
  server.on("/style.css", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!debugAccessAllowed(request)) return;
    sendGzipAsset(request, "text/css; charset=utf-8", style_css_gz_start, style_css_gz_end);
  });
  server.on("/app.js", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!debugAccessAllowed(request)) return;
    sendGzipAsset(request, "application/javascript; charset=utf-8", app_js_gz_start, app_js_gz_end);
  });

  server.on("/api/wifi/saved", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!debugAccessAllowed(request)) return;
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
      if (!debugAccessAllowed(request)) return;
      if (request->contentLength() == 0) {
      request->send(400, "application/json", "{\"error\":\"missing_body\"}");
      }
    },
    nullptr,
    [](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
      if (!debugAccessAllowed(request)) return;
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
    if (!debugAccessAllowed(request)) return;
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
      if (!debugAccessAllowed(request)) return;
      if (request->contentLength() == 0) {
      request->send(400, "application/json", "{\"error\":\"missing_body\"}");
      }
    },
    nullptr,
    [](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
      if (!debugAccessAllowed(request)) return;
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
      if (nextPass.length() > 63 || (nextPass.length() > 0 && nextPass.length() < 8)) {
        request->send(400, "application/json", R"({"error":"invalid_password"})");
        return;
      }
      if (!startWifiSaveAndConnect(nextSsid.c_str(), nextPass.c_str())) {
        request->send(409, "application/json", R"({"error":"busy"})");
        return;
      }
      JsonDocument resp;
      resp["ok"] = true;
      resp["ssid"] = nextSsid;
      resp["message"] = "Testing connection; credentials will be saved after success";
      String out;
      serializeJson(resp, out);
      request->send(202, "application/json", out);
    }
  );

  server.on("/api/status", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!debugAccessAllowed(request)) return;
    request->send(200, "application/json", statusJson());
  });

  server.on("/api/config", HTTP_GET, [](AsyncWebServerRequest* request) {
    if (!debugAccessAllowed(request)) return;
    JsonDocument doc;
    doc["device_name"] = deviceName;
    doc["firmware"] = START_FIRMWARE_VERSION;
    doc["wifi_credentials_editable"] = false;
    doc["display_brightness"] = displayBrightness;
    doc["display_rotation"] = displayRotation;
    doc["display_supported"] = (START_ENABLE_TFT_DISPLAY != 0);
    String out;
    serializeJson(doc, out);
    request->send(200, "application/json", out);
  });

  server.on("/api/config", HTTP_POST,
    [](AsyncWebServerRequest* request) {
      if (!debugAccessAllowed(request)) return;
      if (request->contentLength() == 0) {
      request->send(400, "application/json", "{\"error\":\"missing_body\"}");
      }
    },
    nullptr,
    [](AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
      if (!debugAccessAllowed(request)) return;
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
      bool rotationChanged = false;
      if (doc["display_brightness"].is<int>()) {
        const int value = doc["display_brightness"].as<int>();
        if (value >= 10 && value <= 255) {
          displayBrightness = static_cast<uint8_t>(value);
          prefs.putUChar("tft_bright", displayBrightness);
        }
      }
      if (doc["display_rotation"].is<int>()) {
        const int value = doc["display_rotation"].as<int>();
        if (value >= 0 && value <= 3) {
          rotationChanged = displayRotation != static_cast<uint8_t>(value);
          displayRotation = static_cast<uint8_t>(value);
          prefs.putUChar("tft_rot", displayRotation);
        }
      }
#if START_ENABLE_TFT_DISPLAY
      tftModuleSetSettings(displayBrightness, displayRotation);
#endif
      JsonDocument resp;
      resp["ok"] = true;
      resp["device_name"] = deviceName;
      resp["display_brightness"] = displayBrightness;
      resp["display_rotation"] = displayRotation;
      resp["reboot_required"] = rotationChanged;
      String out;
      serializeJson(resp, out);
      request->send(200, "application/json", out);
      if (rotationChanged) scheduleReboot(700);
    }
  );

  server.on("/api/reboot", HTTP_POST, [](AsyncWebServerRequest* request) {
    if (!debugAccessAllowed(request)) return;
    request->send(202, "application/json", "{\"accepted\":true,\"message\":\"reboot scheduled\"}");
    scheduleReboot(250);
  });

  server.on("/api/ota", HTTP_POST,
    [](AsyncWebServerRequest* request) {
      if (!debugAccessAllowed(request)) return;
      const bool ok = !Update.hasError();
      request->send(ok ? 200 : 500, "application/json",
        ok ? "{\"ok\":true,\"message\":\"Update complete; rebooting\"}"
           : "{\"ok\":false,\"message\":\"Update failed\"}");
      if (ok) { clearBootGuard(); scheduleReboot(300); }
    },
    [](AsyncWebServerRequest* request, String, size_t index, uint8_t* data, size_t len, bool final) {
      if (!debugAccessAllowed(request)) return;
      if (index == 0) {
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
      }
      if (len && Update.write(data, len) != len) Update.printError(Serial);
      if (final && !Update.end(true)) Update.printError(Serial);
    }
  );

  server.onNotFound([](AsyncWebServerRequest* request) {
    if (isSetupApClient(request) && request->method() == HTTP_GET) {
      request->redirect(recoveryMode ? "http://192.168.4.1/recovery" : "http://192.168.4.1/setup");
      return;
    }
    if (!debugAccessAllowed(request)) return;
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
  beginBootGuard();
  beginTaskWatchdog();
  if (recoveryMode) {
    if (startRegisterRecoveryModules) startRegisterRecoveryModules();
  } else if (startRegisterModules) {
    startRegisterModules();
  }
  StartEvents::emitBoot();

  prefs.begin("start", false);
  String savedName = prefs.getString("device", "");
  if (savedName.length() > 0) deviceName = savedName;
  displayBrightness = prefs.getUChar("tft_bright", 255);
  displayRotation = prefs.getUChar("tft_rot", 1);
  if (displayBrightness < 10) displayBrightness = 10;
  if (displayRotation > 3) displayRotation = 1;
#if START_ENABLE_TFT_DISPLAY
  tftModuleSetSettings(displayBrightness, displayRotation);
#endif
  loadSavedWifi();
  if (recoveryMode) startAccessPoint();
  else connectWiFi();

  setupRoutes();
  server.begin();
  Serial.printf("[HTTP] Server started on port %u\n", START_HTTP_PORT);
}

void loop() {
  const unsigned long now = millis();
  if (!recoveryMode && !bootMarkedOk && static_cast<long>(now - bootOkAt) >= 0) markBootHealthy();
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
    startAccessPoint();
  } else if (applyWifiRequest) {
    if(!candidateWifiActive){
      candidateWifiSsid=String(requestedSsid); candidateWifiPassword=String(requestedPassword);
      candidateWifiActive=true; lastCandidateFailed=false; lastCandidateSucceeded=false; candidateWifiStartedAt=now;
      startAccessPoint(); WiFi.disconnect(false,false); WiFi.mode(WIFI_AP_STA);
      StartEvents::emitConnecting(candidateWifiSsid.c_str(),true);
      WiFi.begin(candidateWifiSsid.c_str(),candidateWifiPassword.c_str()); wifiConnectStartedAt=now; wasWifiConnected=false;
      Serial.printf("[NET] Testing new Wi-Fi credentials: %s\n",candidateWifiSsid.c_str());
    }
  }
  if(dnsActive) dnsServer.processNextRequest();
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
  if(connectedNow && candidateWifiActive){
    upsertSavedWifi(candidateWifiSsid,candidateWifiPassword); candidateWifiActive=false; candidateWifiPassword=""; lastCandidateSucceeded=true; candidateWifiSuccessAt=now;
    Serial.println("[NET] New Wi-Fi credentials verified and saved");
  }
  if (connectedNow && !wasWifiConnected) {
    if (apMode && !lastCandidateSucceeded && !lastCandidateFailed) {
      WiFi.softAPdisconnect(true);
      if(dnsActive){dnsServer.stop();dnsActive=false;}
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
  if(candidateWifiActive && now-candidateWifiStartedAt>=25000UL){
    candidateWifiActive=false; candidateWifiPassword=""; lastCandidateFailed=true;
    Serial.println("[NET] Candidate credentials failed; previous credentials retained");
    WiFi.disconnect(false,false);
    WiFi.mode(WIFI_AP_STA);
    if(savedWifiCount>0){wifiSsid=savedWifi[0].ssid;wifiPassword=savedWifi[0].pass;StartEvents::emitConnecting(wifiSsid.c_str(),true);WiFi.begin(wifiSsid.c_str(),wifiPassword.c_str());wifiConnectStartedAt=now;lastApRetryAt=now;}
  }
  if (!apMode && WiFi.status() != WL_CONNECTED &&
      (now - wifiConnectStartedAt) >= 30000UL) {
    startAccessPoint();
  }
  if(apMode && lastCandidateSucceeded && now-candidateWifiSuccessAt>=5000UL){
    WiFi.softAPdisconnect(true); if(dnsActive){dnsServer.stop();dnsActive=false;}
    WiFi.mode(WIFI_STA); apMode=false; Serial.println("[NET] Setup AP stopped after provisioning confirmation window");
  }
  if (!recoveryMode && apMode && savedWifiCount > 0 && !wifiScanActive &&
      (now - lastApRetryAt) >= START_WIFI_RETRY_MS) {
    lastApRetryAt = now;
    startWifiScan(true);
  }
  if(WiFi.status()==WL_CONNECTED && (!internetChecked || now-lastInternetProbeAt>=60000UL)){
    lastInternetProbeAt=now; internetChecked=true; WiFiClient probe; probe.setTimeout(1200);
    internetConnected=probe.connect("1.1.1.1",80,1200); probe.stop();
  } else if(WiFi.status()!=WL_CONNECTED){internetConnected=false;internetChecked=false;}
  if (!apMode && WiFi.status() != WL_CONNECTED &&
      now - lastWifiAttempt >= START_WIFI_RETRY_MS) {
    lastWifiAttempt = now;
    StartEvents::emitConnecting(wifiSsid.c_str(), apMode);
    WiFi.reconnect();
  }
  delay(5);
  feedTaskWatchdog();
}
