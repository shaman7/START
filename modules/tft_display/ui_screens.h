#pragma once
#include <Arduino.h>
namespace TftDisplay {
enum class Screen : uint8_t { SPLASH, CONNECTING, PROVISION_HOME, SCAN, KEYBOARD, RUNNING, ERROR };
void drawSplash();
void drawConnecting(const char* ssid);
void drawProvisionHome(const char* ssid, const char* password, const char* ip);
void drawRunning(const char* ssid, const char* ip);
void drawScan(const char* title, const char* names[], const int rssi[], size_t count);
void drawKeyboard(const char* ssid, const char* password, bool showPassword, uint8_t layout);
}
