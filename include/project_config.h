#pragma once

// START 0.8.2 — temporary open debug profile.
// No project_secrets.h, Setup AP password, Web UI password or ArduinoOTA password.
#define START_DEVICE_NAME "START-ESP32"
#define START_AP_SSID "START-SETUP"
#define START_WIFI_SSID ""
#define START_WIFI_PASSWORD ""
#define START_HTTP_PORT 80
#define START_WIFI_RETRY_MS 30000UL

#ifndef START_FIRMWARE_VERSION
#define START_FIRMWARE_VERSION "0.8.2"
#endif

#ifndef START_BOARD_NAME
#define START_BOARD_NAME "ESP32"
#endif

#ifndef START_ENABLE_TFT_DISPLAY
#define START_ENABLE_TFT_DISPLAY 0
#endif
