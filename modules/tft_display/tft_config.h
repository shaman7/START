#pragma once
#include <LovyanGFX.hpp>

// Pinout распространённой CYD ESP32-2432S028R с ILI9341.
// Перед использованием сверить ревизию платы: некоторые партии имеют ST7789.
namespace TftDisplay {
class Display : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Touch_XPT2046 _touch;
public:
  Display() {
    auto b = _bus.config();
    b.spi_host = SPI2_HOST;
    b.spi_mode = 0;
    b.freq_write = 40000000;
    b.freq_read = 16000000;
    b.spi_3wire = false;
    b.use_lock = true;
    b.dma_channel = SPI_DMA_CH_AUTO;
    b.pin_sclk = 14; b.pin_mosi = 13; b.pin_miso = 12; b.pin_dc = 2;
    _bus.config(b); _panel.setBus(&_bus);

    auto p = _panel.config();
    p.pin_cs = 15; p.pin_rst = -1; p.panel_width = 240; p.panel_height = 320;
    p.offset_x = 0; p.offset_y = 0; p.offset_rotation = 2;
    p.readable = true; p.invert = false; p.rgb_order = false;
    _panel.config(p);

    auto t = _touch.config();
    t.x_min = 300; t.x_max = 3900; t.y_min = 3700; t.y_max = 200;
    t.pin_int = 36; t.bus_shared = false; t.spi_host = -1;
    t.freq = 1000000; t.pin_sclk = 25; t.pin_mosi = 32;
    t.pin_miso = 39; t.pin_cs = 33;
    _touch.config(t); _panel.setTouch(&_touch);
    setPanel(&_panel);
  }
};
} // namespace TftDisplay
