#pragma once
#include <Arduino.h>
namespace TftDisplay {
bool buildWifiQrPayload(const char* ssid, const char* password, char* out, size_t capacity);
bool touchPressed(uint16_t& x, uint16_t& y);
}
