#include "ui_wifi_kb.h"
#include "tft_config.h"
#include <Arduino.h>
#include <cstring>

namespace TftDisplay { extern Display tft; }

namespace TftDisplay {
namespace {
constexpr int TFT_CS_PIN = 15;
constexpr int TOUCH_CS_PIN = 33;
constexpr int TOUCH_IRQ_PIN = 36;
constexpr int TOUCH_CLK_PIN = 25;
constexpr int TOUCH_MOSI_PIN = 32;
constexpr int TOUCH_MISO_PIN = 39;

uint16_t readTouch12(uint8_t command) {
  pinMode(TFT_CS_PIN, OUTPUT);
  digitalWrite(TFT_CS_PIN, HIGH);
  pinMode(TOUCH_CS_PIN, OUTPUT);
  pinMode(TOUCH_CLK_PIN, OUTPUT);
  pinMode(TOUCH_MOSI_PIN, OUTPUT);
  pinMode(TOUCH_MISO_PIN, INPUT);
  digitalWrite(TOUCH_CS_PIN, HIGH);
  digitalWrite(TOUCH_CLK_PIN, LOW);
  delayMicroseconds(2);
  digitalWrite(TOUCH_CS_PIN, LOW);
  delayMicroseconds(2);
  for (int bit = 7; bit >= 0; --bit) {
    digitalWrite(TOUCH_MOSI_PIN, (command & (1U << bit)) ? HIGH : LOW);
    delayMicroseconds(1);
    digitalWrite(TOUCH_CLK_PIN, HIGH);
    delayMicroseconds(1);
    digitalWrite(TOUCH_CLK_PIN, LOW);
    delayMicroseconds(1);
  }
  uint16_t value = 0;
  digitalWrite(TOUCH_MOSI_PIN, LOW);
  for (uint8_t i = 0; i < 16; ++i) {
    digitalWrite(TOUCH_CLK_PIN, HIGH);
    delayMicroseconds(1);
    value = static_cast<uint16_t>((value << 1) | (digitalRead(TOUCH_MISO_PIN) ? 1U : 0U));
    digitalWrite(TOUCH_CLK_PIN, LOW);
    delayMicroseconds(1);
  }
  digitalWrite(TOUCH_CS_PIN, HIGH);
  return static_cast<uint16_t>(value >> 3);
}

int mapTouchAxis(int raw, int rawMin, int rawMax, bool invert, int pixels) {
  if (raw < rawMin) raw = rawMin;
  if (raw > rawMax) raw = rawMax;
  int value = raw - rawMin;
  const int span = rawMax - rawMin;
  if (invert) value = span - value;
  int pixel = (value * pixels) / (span + 1);
  if (pixel < 0) pixel = 0;
  if (pixel >= pixels) pixel = pixels - 1;
  return pixel;
}
} // namespace

bool buildWifiQrPayload(const char* ssid, const char* password, char* out, size_t cap) {
  if (!ssid || !password || !out || cap < 8) return false;
  size_t pos = 0;
  auto add = [&](const char* s) -> bool {
    for (; *s; ++s) {
      if (*s == '\\' || *s == ';' || *s == ',' || *s == '"' || *s == ':') {
        if (pos + 1 >= cap) return false;
        out[pos++] = '\\';
      }
      if (pos + 1 >= cap) return false;
      out[pos++] = *s;
    }
    return true;
  };
  const char* prefix = "WIFI:T:WPA;S:";
  const char* middle = ";P:";
  const char* suffix = ";;";
  if (!add(prefix) || !add(ssid) || !add(middle) || !add(password) || !add(suffix)) return false;
  out[pos] = 0;
  return true;
}

bool touchPressed(uint16_t& x, uint16_t& y) {
  if (digitalRead(TOUCH_IRQ_PIN) != LOW) return false;
  const int rawY = readTouch12(0x90);
  delayMicroseconds(10);
  const int rawX = readTouch12(0xD0);
  delayMicroseconds(10);
  const int rawZ = readTouch12(0xB0);
  if (rawZ < 80 || rawX <= 40 || rawX >= 4055 || rawY <= 40 || rawY >= 4055) return false;
  // Проверенная калибровка BMS-CYD: swap XY, invert X/Y, затем rotation=1.
  int sx = mapTouchAxis(rawY, 380, 3780, true, 320);
  int sy = mapTouchAxis(rawX, 450, 3600, true, 240);
  sx = 319 - sx;
  sy = 239 - sy;
  x = static_cast<uint16_t>(sx);
  y = static_cast<uint16_t>(sy);
  return true;
}
} // namespace TftDisplay
