// wifi_mgr.h — неблокирующее управление Wi-Fi: STA, SETUP_AP, AP_STA.
#pragma once
#include <Arduino.h>
#include <IPAddress.h>
#include <vector>

enum class WifiMode : uint8_t { STA, SETUP_AP, AP_STA };
enum class CandidateState : uint8_t { IDLE, CONNECTING, CONNECTED, FAILED };
enum class ScanState : uint8_t { IDLE, RUNNING, DONE };
enum class InternetState : uint8_t { OFFLINE, CHECKING, ONLINE, NO_INTERNET };

struct WifiScanItem {
  String ssid;
  int32_t rssi;
  bool secure;
};

struct WifiSavedNet {
  String ssid;
  String password;
};

namespace wifi_mgr {

// recovery = true -> принудительный SETUP_AP (Boot Guard).
void begin(bool recovery);
void loop();

WifiMode mode();
const char* modeName();       // "STA" | "SETUP_AP" | "AP_STA"
bool setupMode();             // true, только когда активен SETUP_AP
bool connected();
String ssid();
IPAddress ip();               // STA-IP, либо IP точки доступа, если STA не подключён
int32_t rssi();
String apSsid();

// Кандидат на подключение (POST /api/wifi). Сохранение в NVS — только после успеха.
CandidateState candidateState();
const char* candidateStateName();   // "idle" | "connecting" | "connected" | "failed"
bool startCandidate(const String& ssid, const String& password);

// Асинхронное сканирование.
ScanState scanState();
bool startScan();                   // false — идёт подключение кандидата либо скан не запустился
const std::vector<WifiScanItem>& scanResults();
void resetScanState();              // DONE -> IDLE (результаты отданы, можно сканировать заново)

// Сохранённые сети (до WIFI_MAX_SAVED).
std::vector<WifiSavedNet> saved();
bool deleteSaved(const String& ssid);   // false — такой сети нет

// Импорт из config.json: для уже сохранённых SSID пароль сохраняется, новые
// добавляются с пустым паролем (в экспорте паролей нет).
void importSaved(const std::vector<WifiSavedNet>& nets);

// Проверка интернета (TCP до 1.1.1.1:53 раз в INTERNET_CHECK_INTERVAL_MS).
bool internetChecked();
bool internetConnected();
const char* internetStateName();    // "offline" | "checking" | "online" | "no_internet"

// Перечитать ntp/tz из настроек и запустить SNTP (вызывается при смене настроек).
void restartNtp();

}  // namespace wifi_mgr
