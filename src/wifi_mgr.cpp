#include "wifi_mgr.h"

#include <ArduinoJson.h>
#include <WiFi.h>
#include <esp_mac.h>

#include <algorithm>

#include "config.h"
#include "logs.h"
#include "storage.h"

namespace {

std::vector<WifiSavedNet> s_saved;
WifiMode s_mode = WifiMode::SETUP_AP;
bool s_apOn = false;
String s_apSsid;

// --- кандидат на подключение ---
CandidateState s_cand = CandidateState::IDLE;
String s_candSsid;
String s_candPass;
uint32_t s_candDeadline = 0;
WifiMode s_modeBeforeCand = WifiMode::SETUP_AP;

// --- скан ---
ScanState s_scan = ScanState::IDLE;
std::vector<WifiScanItem> s_scanItems;
bool s_scanTempSta = false;

// --- автоподключение к сохранённым сетям ---
bool s_savedActive = false;
size_t s_savedIdx = 0;
uint32_t s_savedDeadline = 0;
uint32_t s_retryAt = 0;

// --- интернет ---
InternetState s_inet = InternetState::OFFLINE;
bool s_inetChecked = false;
uint32_t s_inetNext = 0;

// --- состояние линка ---
bool s_linkWasUp = false;
uint32_t s_linkLostAt = 0;

// ---------------------------------------------------------------- storage

int findSaved(const String& ssid) {
  for (size_t i = 0; i < s_saved.size(); i++) {
    if (s_saved[i].ssid == ssid) return (int)i;
  }
  return -1;
}

void loadSaved() {
  s_saved.clear();
  String raw = storage::getString("wifi_nets", "");
  if (raw.length() == 0) return;
  JsonDocument doc;
  if (deserializeJson(doc, raw) != DeserializationError::Ok || !doc.is<JsonArray>()) return;
  JsonArray arr = doc.as<JsonArray>();
  for (size_t i = 0; i < arr.size() && s_saved.size() < WIFI_MAX_SAVED; i++) {
    JsonObject o = arr[i];
    const char* ss = o["s"] | "";
    if (ss[0] == 0) continue;
    if (findSaved(ss) >= 0) continue;
    WifiSavedNet n;
    n.ssid = ss;
    n.password = String(o["p"] | "");
    s_saved.push_back(n);
  }
  // Последняя удачная сеть — первой в списке попыток.
  String last = storage::getString("wifi_last", "");
  if (last.length()) {
    int idx = findSaved(last);
    if (idx > 0) std::rotate(s_saved.begin(), s_saved.begin() + idx, s_saved.begin() + idx + 1);
  }
}

void persistSaved() {
  JsonDocument doc;
  JsonArray arr = doc.to<JsonArray>();
  for (size_t i = 0; i < s_saved.size(); i++) {
    JsonObject o = arr.add<JsonObject>();
    o["s"] = s_saved[i].ssid;
    o["p"] = s_saved[i].password;
  }
  String out;
  serializeJson(doc, out);
  storage::setString("wifi_nets", out);
}

void saveNet(const String& ssid, const String& pass) {
  int idx = findSaved(ssid);
  if (idx >= 0) {
    s_saved[idx].password = pass;
  } else {
    if (s_saved.size() >= WIFI_MAX_SAVED) s_saved.erase(s_saved.begin());
    WifiSavedNet n;
    n.ssid = ssid;
    n.password = pass;
    s_saved.push_back(n);
  }
  persistSaved();
}

// ---------------------------------------------------------------- режимы

bool isConnected() { return WiFi.status() == WL_CONNECTED; }

void startSetupAp() {
  WiFi.disconnect(false, false);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(s_apSsid.c_str(), AP_PASSWORD);
  s_apOn = true;
  s_mode = WifiMode::SETUP_AP;
  s_savedActive = false;
  logs::add("Wi-Fi: SETUP_AP, точка доступа %s", s_apSsid.c_str());
}

void startApSta() {
  if (!s_apOn) {
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(s_apSsid.c_str(), AP_PASSWORD);
    s_apOn = true;
    logs::add("Wi-Fi: поднята точка доступа %s (192.168.4.1)", s_apSsid.c_str());
  } else {
    WiFi.mode(WIFI_AP_STA);
  }
  s_mode = WifiMode::AP_STA;
  s_retryAt = millis() + 15000;
}

void stopApGoSta() {
  if (s_apOn) {
    WiFi.softAPdisconnect(true);
    s_apOn = false;
  }
  WiFi.mode(WIFI_STA);
  s_mode = WifiMode::STA;
  s_savedActive = false;
  logs::add("Wi-Fi: режим STA, точка доступа выключена");
}

void connectSavedAttempt() {
  if (s_saved.empty()) {
    startSetupAp();
    return;
  }
  if (s_savedIdx >= s_saved.size()) s_savedIdx = 0;
  WiFi.disconnect(false, false);
  WiFi.begin(s_saved[s_savedIdx].ssid.c_str(), s_saved[s_savedIdx].password.c_str());
  s_savedDeadline = millis() + WIFI_SAVED_TIMEOUT_MS;
  s_savedActive = true;
  logs::add("Wi-Fi: подключение к сохранённой сети %s", s_saved[s_savedIdx].ssid.c_str());
}

void handleSavedCycling() {
  if (isConnected()) {
    if (s_savedActive) {
      s_savedActive = false;
      // запомнить удачную сеть, чтобы в следующий раз пробовать её первой
      if (s_saved.size() > 1 && s_savedIdx < s_saved.size()) {
        storage::setString("wifi_last", s_saved[s_savedIdx].ssid);
      }
    }
    return;
  }

  if (s_savedActive) {
    if (millis() < s_savedDeadline) return;
    s_savedIdx++;
    if (s_savedIdx >= s_saved.size()) {
      s_savedActive = false;
      s_retryAt = millis() + 30000;
      logs::add("Wi-Fi: сохранённые сети недоступны");
      if (s_mode == WifiMode::STA) startApSta();
      return;
    }
    connectSavedAttempt();
    return;
  }

  if (s_mode == WifiMode::AP_STA && millis() >= s_retryAt) {
    s_savedIdx = 0;
    connectSavedAttempt();
  } else if (s_mode == WifiMode::STA && millis() - s_linkLostAt > 20000) {
    startApSta();  // сохранённая сеть пропала — поднимаем AP и продолжаем попытки
  }
}

void handleCandidate() {
  if (isConnected() && WiFi.SSID() == s_candSsid) {
    s_cand = CandidateState::CONNECTED;
    saveNet(s_candSsid, s_candPass);
    storage::setString("wifi_last", s_candSsid);
    logs::add("Wi-Fi: сеть %s подтверждена и сохранена", s_candSsid.c_str());
    stopApGoSta();
    return;
  }
  if (millis() < s_candDeadline) return;

  s_cand = CandidateState::FAILED;
  logs::add("Wi-Fi: не удалось подключиться к %s", s_candSsid.c_str());
  WiFi.disconnect(false, false);

  if (s_modeBeforeCand == WifiMode::SETUP_AP) {
    startSetupAp();
  } else if (s_modeBeforeCand == WifiMode::AP_STA) {
    s_mode = WifiMode::AP_STA;
    s_retryAt = millis() + 15000;
  } else {  // был STA
    if (s_apOn) {
      WiFi.softAPdisconnect(true);
      s_apOn = false;
    }
    WiFi.mode(WIFI_STA);
    s_mode = WifiMode::STA;
    s_savedActive = false;
    s_linkLostAt = millis();
  }
}

void handleScan() {
  int n = WiFi.scanComplete();
  if (n == WIFI_SCAN_RUNNING) return;

  if (n < 0) {  // FAILED
    s_scan = ScanState::IDLE;
    logs::add("Wi-Fi: сканирование не удалось");
  } else {
    s_scanItems.clear();
    for (int i = 0; i < n; i++) {
      String ss = WiFi.SSID(i);
      if (ss.length() == 0) continue;
      int32_t rssi = WiFi.RSSI(i);
      bool secure = WiFi.encryptionType(i) != WIFI_AUTH_OPEN;
      bool merged = false;
      for (size_t j = 0; j < s_scanItems.size(); j++) {
        if (s_scanItems[j].ssid == ss) {
          if (rssi > s_scanItems[j].rssi) s_scanItems[j].rssi = rssi;
          merged = true;
          break;
        }
      }
      if (!merged) {
        WifiScanItem it;
        it.ssid = ss;
        it.rssi = rssi;
        it.secure = secure;
        s_scanItems.push_back(it);
      }
    }
    std::sort(s_scanItems.begin(), s_scanItems.end(),
              [](const WifiScanItem& a, const WifiScanItem& b) { return a.rssi > b.rssi; });
    if (s_scanItems.size() > WIFI_SCAN_MAX) s_scanItems.resize(WIFI_SCAN_MAX);
    s_scan = ScanState::DONE;
  }
  WiFi.scanDelete();

  if (s_scanTempSta) {
    s_scanTempSta = false;
    if (s_mode == WifiMode::SETUP_AP) WiFi.mode(WIFI_AP);
  }
}

void handleInternet() {
  if (!isConnected() || s_cand == CandidateState::CONNECTING) return;
  if (millis() < s_inetNext) return;
  s_inetNext = millis() + INTERNET_CHECK_INTERVAL_MS;
  s_inet = InternetState::CHECKING;
  WiFiClient c;
  // Короткий таймаут: проверка занимает не больше 0.8 с раз в 30 с.
  bool ok = c.connect(IPAddress(1, 1, 1, 1), 53, 800);
  c.stop();
  s_inetChecked = true;
  s_inet = ok ? InternetState::ONLINE : InternetState::NO_INTERNET;
}

}  // namespace

// ---------------------------------------------------------------- public

namespace wifi_mgr {

void begin(bool recovery) {
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char suffix[8];
  snprintf(suffix, sizeof(suffix), "%02X%02X", mac[4], mac[5]);
  s_apSsid = String(AP_SSID_PREFIX) + suffix;

  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);

  loadSaved();
  s_linkLostAt = millis();

  if (recovery) {
    logs::add("Wi-Fi: recovery_mode — принудительный SETUP_AP");
    startSetupAp();
    return;
  }
  if (s_saved.empty()) {
    startSetupAp();
    return;
  }
  WiFi.mode(WIFI_STA);
  s_mode = WifiMode::STA;
  s_savedIdx = 0;
  connectSavedAttempt();
}

void loop() {
  if (s_scan == ScanState::RUNNING) handleScan();

  if (s_cand == CandidateState::CONNECTING) {
    handleCandidate();
  } else {
    handleSavedCycling();
  }

  bool up = isConnected();
  if (up && !s_linkWasUp) {
    s_linkWasUp = true;
    logs::add("Wi-Fi: подключено к %s, IP %s, RSSI %d", WiFi.SSID().c_str(),
              WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
    if (s_mode == WifiMode::AP_STA && s_cand != CandidateState::CONNECTING) stopApGoSta();
    restartNtp();
    s_inetNext = 0;
  } else if (!up && s_linkWasUp) {
    s_linkWasUp = false;
    s_linkLostAt = millis();
    s_inet = InternetState::OFFLINE;
    s_inetChecked = false;
    logs::add("Wi-Fi: соединение потеряно");
  }

  handleInternet();
}

WifiMode mode() { return s_mode; }

const char* modeName() {
  switch (s_mode) {
    case WifiMode::STA: return "STA";
    case WifiMode::SETUP_AP: return "SETUP_AP";
    case WifiMode::AP_STA: return "AP_STA";
  }
  return "SETUP_AP";
}

bool setupMode() { return s_mode == WifiMode::SETUP_AP; }
bool connected() { return isConnected(); }

String ssid() { return isConnected() ? WiFi.SSID() : String(); }

IPAddress ip() {
  if (isConnected()) return WiFi.localIP();
  if (s_apOn) return WiFi.softAPIP();
  return IPAddress(0, 0, 0, 0);
}

int32_t rssi() { return isConnected() ? WiFi.RSSI() : 0; }

String apSsid() { return s_apSsid; }

CandidateState candidateState() { return s_cand; }

const char* candidateStateName() {
  switch (s_cand) {
    case CandidateState::IDLE: return "idle";
    case CandidateState::CONNECTING: return "connecting";
    case CandidateState::CONNECTED: return "connected";
    case CandidateState::FAILED: return "failed";
  }
  return "idle";
}

bool startCandidate(const String& ssid, const String& password) {
  if (s_cand == CandidateState::CONNECTING) return false;
  if (ssid.length() == 0 || ssid.length() > 32) return false;
  if (password.length() != 0 && (password.length() < 8 || password.length() > 63)) return false;

  // Прервать скан, если шёл.
  if (s_scan == ScanState::RUNNING) {
    WiFi.scanDelete();
    s_scan = ScanState::IDLE;
    s_scanTempSta = false;
  } else if (s_scan == ScanState::DONE) {
    s_scan = ScanState::IDLE;
  }

  s_modeBeforeCand = s_mode;
  s_savedActive = false;
  s_candSsid = ssid;
  s_candPass = password;

  // Точку доступа держим включённой, пока идёт проверка: страница настроек не пропадёт.
  if (!s_apOn) {
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP(s_apSsid.c_str(), AP_PASSWORD);
    s_apOn = true;
  } else {
    WiFi.mode(WIFI_AP_STA);
  }
  WiFi.disconnect(false, false);
  WiFi.begin(ssid.c_str(), password.c_str());

  s_cand = CandidateState::CONNECTING;
  s_candDeadline = millis() + WIFI_CANDIDATE_TIMEOUT_MS;
  logs::add("Wi-Fi: проверка сети %s", ssid.c_str());
  return true;
}

ScanState scanState() { return s_scan; }

bool startScan() {
  if (s_cand == CandidateState::CONNECTING) return false;
  if (s_scan == ScanState::RUNNING) return true;

  s_scanItems.clear();
  WiFi.scanDelete();

  bool temp = false;
  if (WiFi.getMode() == WIFI_AP) {
    WiFi.mode(WIFI_AP_STA);  // сканировать может только STA-интерфейс
    temp = true;
  }
  int r = WiFi.scanNetworks(true /*async*/, true /*show_hidden*/);
  if (r == WIFI_SCAN_FAILED) {
    if (temp && s_mode == WifiMode::SETUP_AP) WiFi.mode(WIFI_AP);
    logs::add("Wi-Fi: не удалось запустить сканирование");
    return false;
  }
  s_scanTempSta = temp;
  s_scan = ScanState::RUNNING;
  return true;
}

const std::vector<WifiScanItem>& scanResults() { return s_scanItems; }

void resetScanState() {
  if (s_scan == ScanState::DONE) s_scan = ScanState::IDLE;
}

std::vector<WifiSavedNet> saved() { return s_saved; }

void importSaved(const std::vector<WifiSavedNet>& nets) {
  for (size_t i = 0; i < nets.size() && s_saved.size() < WIFI_MAX_SAVED; i++) {
    const String& ss = nets[i].ssid;
    if (ss.length() == 0 || findSaved(ss) >= 0) continue;  // существующий SSID — пароль не трогаем
    WifiSavedNet n;
    n.ssid = ss;
    n.password = "";
    s_saved.push_back(n);
  }
  persistSaved();
}

bool deleteSaved(const String& ssid) {
  int idx = findSaved(ssid);
  if (idx < 0) return false;
  bool wasActive = isConnected() && WiFi.SSID() == ssid;
  s_saved.erase(s_saved.begin() + idx);
  persistSaved();
  logs::add("Wi-Fi: сеть %s удалена из сохранённых", ssid.c_str());

  if (s_saved.empty()) {
    if (s_mode != WifiMode::SETUP_AP) startSetupAp();
  } else if (wasActive) {
    WiFi.disconnect(false, false);
    s_linkLostAt = millis();
    s_savedIdx = 0;
    if (s_mode == WifiMode::STA) startApSta();
    connectSavedAttempt();
  }
  return true;
}

bool internetChecked() { return s_inetChecked; }
bool internetConnected() { return s_inet == InternetState::ONLINE; }

const char* internetStateName() {
  switch (s_inet) {
    case InternetState::OFFLINE: return "offline";
    case InternetState::CHECKING: return "checking";
    case InternetState::ONLINE: return "online";
    case InternetState::NO_INTERNET: return "no_internet";
  }
  return "offline";
}

void restartNtp() {
  String ntp = storage::getString("ntp", NTP_DEFAULT);
  int32_t tz = storage::getInt("tz", 0);
  if (tz < -720) tz = -720;
  if (tz > 840) tz = 840;
  configTime(tz * 60, 0, ntp.c_str());
  int32_t a = tz < 0 ? -tz : tz;
  logs::add("NTP: %s, UTC%c%d:%02d", ntp.c_str(), tz < 0 ? '-' : '+', (int)(a / 60), (int)(a % 60));
}

}  // namespace wifi_mgr
