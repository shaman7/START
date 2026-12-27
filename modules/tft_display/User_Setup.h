#pragma once

// Изолированный профиль для ESP32-2432S028R (CYD), перенесён из BMS-CYD.
// Включается только в PlatformIO environment esp32-cyd.
#define USER_SETUP_INFO "START CYD ESP32-2432S028R"

#define ILI9341_2_DRIVER
#define TFT_WIDTH 320
#define TFT_HEIGHT 240

#define TFT_MOSI 13
#define TFT_SCLK 14
#define TFT_CS 15
#define TFT_DC 2
#define TFT_RST -1
#define TFT_MISO -1
#define TFT_BL 21
#define TFT_BACKLIGHT_ON 1

#define LOAD_GLCD
#define LOAD_FONT2
#define LOAD_GFXFF

#define SPI_FREQUENCY 27000000
#define SPI_READ_FREQUENCY 20000000
