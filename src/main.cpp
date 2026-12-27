// main.cpp — START v1.0.0 (ESP32-2432S028 CYD): инициализация модулей,
// Boot Guard, кнопка BOOT (factory reset), ArduinoOTA, неблокирующий loop().
#include <Arduino.h>
#include <ArduinoOTA.h>
#include <Esp.h>
#include <WiFi.h>
#include <esp_system.h>

#include "config.h"
#include "display_mod.h"
#include "logs.h"
#include "mqtt_mod.h"
#include "storage.h"
#include "sys.h"
#include "web_server.h"
#include "wifi_mgr.h"

namespace {

bool s_recovery = false;
uint32_t s_bootFailures = 0;
bool s_arduinoOtaReady = false;

bool s_rebootPending = false;
bool s_factoryResetPending = false;
uint32_t s_rebootAt = 0;

bool s_bootStable = false;

bool s_btnDown = false;
uint32_t s_btnDownAt = 0;
bool s_btnFired = false;

uint32_t s_statusAt = 0;

const char* resetReasonText(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "poweron";
    case ESP_RST_EXT: return "ext";
    case ESP_RST_SW: return "sw";
    case ESP_RST_PANIC: return "panic";
    case ESP_RST_INT_WDT: return "int_wdt";
    case ESP_RST_TASK_WDT: return "task_wdt";
    case ESP_RST_WDT: return "wdt";
    case ESP_RST_DEEPSLEEP: return "deepsleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO: return "sdio";
    default: return "unknown";
  }
}

// Удержание BOOT (GPIO0) >= BTN_BOOT_HOLD_MS -> полный сброс NVS.
void handleBootButton() {
  bool down = (digitalRead(PIN_BTN_BOOT) == LOW);
  uint32_t now = millis();
  if (!down) {
    s_btnDown = false;
    return;
  }
  if (!s_btnDown) {
    s_btnDown = true;
    s_btnDownAt = now;
    s_btnFired = false;
    return;
  }
  if (!s_btnFired && (now - s_btnDownAt) >= BTN_BOOT_HOLD_MS) {
    s_btnFired = true;
    logs::add("BOOT удержан %u мс -> factory reset", (unsigned)(now - s_btnDownAt));
    sys::requestFactoryReset();
  }
}

// 10-15 секунд стабильной работы -> сбрасываем boot_failures (Boot Guard).
void handleBootGuard() {
  if (s_bootStable || millis() < BOOT_GUARD_STABLE_MS) return;
  s_bootStable = true;
  if (storage::getBootFailures() != 0) {
    storage::setBootFailures(0);
    logs::add("Boot Guard: стабильная работа, boot_failures сброшен");
  }
}

void otaBegin() {
  uint32_t mac = (uint32_t)(ESP.getEfuseMac() & 0xFFFFFF);
  char host[24];
  snprintf(host, sizeof(host), "start-%06x", (unsigned)mac);
  const uint16_t otaPort = 3232;   // ядро ESP32 2.x не отдаёт порт наружу, поэтому держим его здесь
  ArduinoOTA.setPort(otaPort);
  ArduinoOTA.setHostname(host);
  ArduinoOTA.onStart([]() {
    logs::add("ArduinoOTA: начало приёма (%s)",
              ArduinoOTA.getCommand() == U_FLASH ? "firmware" : "filesystem");
  });
  ArduinoOTA.onEnd([]() { logs::add("ArduinoOTA: приём завершён, перезагрузка"); });
  ArduinoOTA.onError([](ota_error_t e) { logs::add("ArduinoOTA: ошибка %u", (unsigned)e); });
  ArduinoOTA.begin();
  s_arduinoOtaReady = true;
  logs::add("ArduinoOTA: готов, хост %s, порт %u", host, (unsigned)otaPort);
}

// Короткая сводка на TFT (обновляется раз в 3 с; перерисовка только при изменении).
void updateDisplayStatus() {
  if (millis() - s_statusAt < 3000) return;
  s_statusAt = millis();
  if (!display_mod::enabled()) return;

  String l1 = String("START v") + START_VERSION + (s_recovery ? "  RECOVERY" : "");
  String l2;
  if (wifi_mgr::connected()) {
    l2 = wifi_mgr::ssid() + " " + wifi_mgr::ip().toString();
  } else if (wifi_mgr::setupMode()) {
    l2 = String("AP: ") + wifi_mgr::apSsid();
  } else {
    l2 = String("Wi-Fi: ") + wifi_mgr::modeName();
  }
  const char* mq = !mqtt_mod::enabled() ? "off" : (mqtt_mod::connected() ? "on" : "wait");
  String l3 = String("MQTT ") + mq + "  heap " + String((unsigned)(ESP.getFreeHeap() / 1024)) + "k";
  display_mod::setStatus(l1, l2, l3);
}

void handlePending() {
  if (s_factoryResetPending && (int32_t)(millis() - s_rebootAt) >= 0) {
    s_factoryResetPending = false;
    logs::add("Factory reset: очистка NVS и перезагрузка");
    storage::clearAll();
    ESP.restart();
  }
  if (s_rebootPending && (int32_t)(millis() - s_rebootAt) >= 0) {
    s_rebootPending = false;
    ESP.restart();
  }
}

}  // namespace

// ---------------------------------------------------------------- sys::

namespace sys {

bool recoveryMode() { return s_recovery; }
uint32_t bootFailures() { return s_bootFailures; }
bool arduinoOtaReady() { return s_arduinoOtaReady; }
const char* resetReasonName() { return resetReasonText(esp_reset_reason()); }

void requestReboot(uint32_t delayMs) {
  s_rebootPending = true;
  s_rebootAt = millis() + delayMs;
}

void requestFactoryReset() {
  s_factoryResetPending = true;
  s_rebootAt = millis() + 300;  // дать HTTP-ответу уйти клиенту
}

}  // namespace sys

// ---------------------------------------------------------------- setup / loop

void setup() {
  Serial.begin(115200);
  pinMode(PIN_BTN_BOOT, INPUT_PULLUP);

  storage::begin();
  if (storage::schemaVersion() != START_SCHEMA_VERSION) {
    storage::setSchemaVersion(START_SCHEMA_VERSION);
  }

  // Boot Guard: каждый старт инкрементирует счётчик аварийных запусков.
  s_bootFailures = storage::getBootFailures() + 1;
  storage::setBootFailures(s_bootFailures);
  s_recovery = (s_bootFailures >= BOOT_GUARD_LIMIT);

  logs::add("START v%s: reset=%s, boot_failures=%u%s", START_VERSION, sys::resetReasonName(),
            (unsigned)s_bootFailures, s_recovery ? " -> RECOVERY_MODE" : "");

  display_mod::begin();
  wifi_mgr::begin(s_recovery);
  mqtt_mod::begin();
  web_server::begin();

  if (display_mod::enabled()) {
    display_mod::setStatus(String("START v") + START_VERSION,
                           wifi_mgr::setupMode() ? String("AP: ") + wifi_mgr::apSsid() : String("Wi-Fi..."),
                           s_recovery ? String("RECOVERY: Web OTA") : String("boot #") + String((unsigned)s_bootFailures));
  }
  s_statusAt = millis();
}

void loop() {
  handleBootButton();
  wifi_mgr::loop();
  mqtt_mod::loop();
  display_mod::loop();
  web_server::loop();

  if (wifi_mgr::connected() && !s_arduinoOtaReady) otaBegin();
  if (s_arduinoOtaReady) ArduinoOTA.handle();

  handleBootGuard();
  updateDisplayStatus();
  handlePending();
}
