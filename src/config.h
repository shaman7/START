// START v1.0.0 — общие константы и пины платы ESP32-2432S028 (CYD, 4 MB Flash)
#pragma once

#define START_VERSION        "1.0.0"
#define START_DEVICE_NAME    "CYD"
#define START_BOARD_NAME     "ESP32-2432S028 (CYD)"
#define START_SCHEMA_VERSION 1

// ---------------- TFT ST7789 240x320 (HSPI) ----------------
// На CYD дисплей сидит на отдельной шине HSPI: MOSI 13, MISO 12, SCLK 14.
#define PIN_TFT_MOSI 13
#define PIN_TFT_MISO 12
#define PIN_TFT_SCLK 14
#define PIN_TFT_CS   15
#define PIN_TFT_DC   2
#define PIN_TFT_RST  -1          // сброс дисплея не разведён
#define PIN_TFT_BL   21          // подсветка (PWM через LEDC)
#define TFT_WIDTH    240
#define TFT_HEIGHT   320
#define TFT_BL_CHANNEL 7         // LEDC-канал (Arduino tone() занимает 0/1)
#define TFT_BL_FREQ    5000
#define TFT_BL_RES     8
#define TFT_DEFAULT_BRIGHTNESS 70
#define TFT_DEFAULT_ROTATION   1 // 1 = альбомная 320x240

// ---------------- Touch XPT2046 (отдельные пины, bit-bang) ----------------
#define PIN_TOUCH_CLK  25
#define PIN_TOUCH_DIN  32
#define PIN_TOUCH_DOUT 39
#define PIN_TOUCH_CS   33
#define PIN_TOUCH_IRQ  36
// Сырые 12-битные границы тач-панели; при промахах подстройте по тестовому кадру.
#define TOUCH_RAW_X_MIN 300
#define TOUCH_RAW_X_MAX 3850
#define TOUCH_RAW_Y_MIN 300
#define TOUCH_RAW_Y_MAX 3850

// ---------------- Кнопка BOOT ----------------
#define PIN_BTN_BOOT      0
#define BTN_BOOT_HOLD_MS  5000   // удержание -> сброс настроек (factory reset)

// Локальные параметры: include/secrets.h (не коммитится).
#if __has_include(<secrets.h>)
#include <secrets.h>
#endif

// ---------------- Точка доступа SETUP_AP ----------------
#define AP_SSID_PREFIX "START-"
#ifndef AP_PASSWORD
#define AP_PASSWORD "start1234"  // Только для первичной локальной настройки; замените в secrets.h.
#endif

// ---------------- Boot Guard ----------------
#define BOOT_GUARD_LIMIT      3       // столько неудачных стартов подряд -> recovery
#define BOOT_GUARD_STABLE_MS  12000   // столько стабильной работы -> сброс счётчика

// ---------------- HTTP Basic Auth для опасных POST ----------------
#ifndef WEB_AUTH_USER
#define WEB_AUTH_USER "admin"
#endif
#ifndef WEB_AUTH_PASSWORD
#define WEB_AUTH_PASSWORD ""
#endif

// ---------------- Wi-Fi ----------------
#define WIFI_MAX_SAVED            5
#define WIFI_CANDIDATE_TIMEOUT_MS 15000
#define WIFI_SAVED_TIMEOUT_MS     12000
#define WIFI_SCAN_MAX             20

// ---------------- Прочее ----------------
#define LOGS_CAPACITY              80
#define NTP_DEFAULT                "pool.ntp.org"
#define MQTT_DEFAULT_PORT          1883
#define MQTT_RECONNECT_MS          5000
#define INTERNET_CHECK_INTERVAL_MS 30000
