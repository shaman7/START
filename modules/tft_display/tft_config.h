#pragma once
#include <TFT_eSPI.h>

// Дисплейный backend из проверенного профиля BMS-CYD.
// GPIO, контроллер и SPI clock заданы в локальном User_Setup.h.
namespace TftDisplay {
using Display = TFT_eSPI;
} // namespace TftDisplay
