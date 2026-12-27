#include "display_tft.h"

// Legacy status-only TFT renderer. The START v0.6 CYD UI is implemented by
// modules/tft_display and uses LovyanGFX; keep this older TFT_eSPI renderer
// opt-in so it cannot be pulled into the CYD build accidentally.
#if defined(START_ENABLE_LEGACY_TFT_STATUS) && START_ENABLE_LEGACY_TFT_STATUS
#include <TFT_eSPI.h>

namespace {
TFT_eSPI tft = TFT_eSPI();
bool initialized = false;
unsigned long lastDrawMs = 0;
constexpr unsigned long kRefreshMs = 1000UL;

String formatUptime(unsigned long ms) {
  unsigned long s = ms / 1000UL;
  unsigned long m = s / 60UL;
  unsigned long h = m / 60UL;
  char buf[24];
  snprintf(buf, sizeof(buf), "%luh %02lum %02lus", h, m % 60UL, s % 60UL);
  return String(buf);
}

void drawStaticHeader(const String& device, const String& version) {
  tft.fillScreen(TFT_BLACK);
  tft.fillRect(0, 0, 320, 36, tft.color565(20, 40, 80));
  tft.setTextColor(TFT_WHITE, tft.color565(20, 40, 80));
  tft.setTextSize(2);
  tft.setCursor(10, 10);
  tft.print(device);

  tft.setTextSize(1);
  tft.setCursor(250, 14);
  tft.print("v");
  tft.print(version);
}
}  // namespace

void displayInit() {
#if defined(TFT_BL) && (TFT_BL >= 0)
  pinMode(TFT_BL, OUTPUT);
  digitalWrite(TFT_BL, TFT_BACKLIGHT_ON);
#endif
  tft.init();
  tft.setRotation(1);  // Landscape 320x240 for ESP32-2432S028
  drawStaticHeader(START_DEVICE_NAME, START_FIRMWARE_VERSION);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.setTextSize(2);
  tft.setCursor(10, 56);
  tft.print("Booting...");
  initialized = true;
}

void displayUpdate(const DisplayStatus& st) {
  if (!initialized) return;
  const unsigned long now = millis();
  if (lastDrawMs != 0 && (now - lastDrawMs) < kRefreshMs) return;
  lastDrawMs = now;

  // Clear content area only to avoid full-screen flicker.
  tft.fillRect(0, 40, 320, 200, TFT_BLACK);

  tft.setTextSize(2);
  tft.setCursor(10, 50);
  tft.setTextColor(st.wifiConnected ? TFT_GREEN : TFT_YELLOW, TFT_BLACK);
  tft.print(st.mode);
  tft.print(": ");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.print(st.ssid.length() ? st.ssid : "-");

  tft.setCursor(10, 82);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.print("IP: ");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.print(st.ip);

  tft.setCursor(10, 114);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.print("RSSI: ");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.printf("%d dBm", static_cast<int>(st.rssi));

  tft.setCursor(10, 146);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.print("Heap: ");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.printf("%u B", static_cast<unsigned>(st.heapFree));

  tft.setCursor(10, 178);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.print("Up: ");
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.print(formatUptime(st.uptimeMs));

  tft.setTextSize(1);
  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.setCursor(10, 222);
  tft.print("ESP32-2432S028 | START v");
  tft.print(st.version);
}
#endif
