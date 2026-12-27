#pragma once
// Lean START core configuration. Credentials live in project_secrets.h.
#include "project_secrets.h"

// Compile-time rejection of untouched example credentials.
constexpr bool startSecretEquals(const char* a, const char* b) {
  return (*a == *b) && (*a == '\0' || startSecretEquals(a + 1, b + 1));
}

#define START_DEVICE_NAME "START-ESP32"
#define START_AP_SSID "START-SETUP"
#define START_WIFI_SSID ""
#define START_WIFI_PASSWORD ""
#define START_HTTP_PORT 80
#define START_WIFI_RETRY_MS 30000UL
#ifndef START_FIRMWARE_VERSION\n#define START_FIRMWARE_VERSION "0.8.1"\n#endif

#ifndef START_BOARD_NAME
#define START_BOARD_NAME "ESP32"
#endif

#ifndef START_ENABLE_TFT_DISPLAY
#define START_ENABLE_TFT_DISPLAY 0
#endif

static_assert(START_SECRETS_CONFIGURED == 1,
              "Set START_SECRETS_CONFIGURED to 1 after changing local secrets");
static_assert(sizeof(START_AP_PASSWORD) >= 9,
              "START_AP_PASSWORD must contain at least 8 characters");
static_assert(!startSecretEquals(START_AP_PASSWORD, "CHANGE_THIS_AP_PASSWORD"),
              "Replace the example Setup AP secret seed");
static_assert(sizeof(START_AUTH_USER) > 1,
              "START_AUTH_USER must not be empty");
static_assert(!startSecretEquals(START_AUTH_USER, "admin"),
              "Replace the example HTTP Basic Auth username");
#ifndef START_ALLOW_WEAK_TEST_CREDENTIALS
static_assert(sizeof(START_AUTH_PASSWORD) >= 13,
              "START_AUTH_PASSWORD must contain at least 12 characters");
static_assert(!startSecretEquals(START_AUTH_PASSWORD, "CHANGE_THIS_ADMIN_PASSWORD"),
              "Replace the example HTTP Basic Auth password");
#endif
static_assert(sizeof(START_ARDUINO_OTA_PASSWORD) >= 13,
              "START_ARDUINO_OTA_PASSWORD must contain at least 12 characters");
static_assert(!startSecretEquals(START_ARDUINO_OTA_PASSWORD, "CHANGE_THIS_OTA_PASSWORD"),
              "Replace the example ArduinoOTA password");
