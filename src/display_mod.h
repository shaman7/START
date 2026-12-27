// display_mod.h — дисплей ST7789 (CYD) + тачскрин XPT2046.
// Настройки (яркость/поворот/зеркала) хранятся в NVS; test_pattern — разовый, не сохраняется.
#pragma once
#include <Arduino.h>

namespace display_mod {

bool begin();
bool enabled();

void loop();

void setBrightness(uint8_t pct);   // 0..100 (сохраняется в NVS)
uint8_t brightness();
void setRotation(uint8_t r);       // 0..3 (сохраняется; синхронно меняет карту тачскрина)
uint8_t rotation();
void setMirror(bool x, bool y);    // зеркалирование осей тачскрина (сохраняется)
bool mirrorX();
bool mirrorY();

// Разовая отрисовка калибровочного кадра (в NVS не пишется).
void drawTestPattern();

// Строки статуса, которые модуль сам перерисовывает при изменении.
void setStatus(const String& line1, const String& line2, const String& line3);

// Тачскрин: координаты уже приведены к текущему повороту и зеркалам.
bool touchPressed();
bool readTouch(uint16_t& x, uint16_t& y);

}  // namespace display_mod
