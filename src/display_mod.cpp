#include "display_mod.h"

#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <SPI.h>

#include "config.h"
#include "storage.h"

namespace {

SPIClass s_hspi(HSPI);
Adafruit_ST7789 s_tft(&s_hspi, PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);

bool s_ok = false;
bool s_backlightPwmReady = false;
uint8_t s_bright = TFT_DEFAULT_BRIGHTNESS;
uint8_t s_rot = TFT_DEFAULT_ROTATION;
bool s_mx = false;
bool s_my = false;
uint16_t s_w = TFT_WIDTH;
uint16_t s_h = TFT_HEIGHT;

String s_line[3];
bool s_statusChanged = true;
uint32_t s_testUntil = 0;  // пока идёт калибровочный кадр, статус не затирает его

uint8_t clampU8(int v, int lo, int hi) {
  if (v < lo) return (uint8_t)lo;
  if (v > hi) return (uint8_t)hi;
  return (uint8_t)v;
}

void applyBrightness() {
  if (s_backlightPwmReady) {
    ledcWrite(PIN_TFT_BL, (uint32_t)s_bright * 255 / 100);
  }
}

// ---------------- XPT2046 (bit-bang, отдельные пины CYD) ----------------

uint16_t xptTransfer(uint8_t cmd) {
  uint16_t v = 0;
  digitalWrite(PIN_TOUCH_CS, LOW);
  for (int i = 7; i >= 0; i--) {
    digitalWrite(PIN_TOUCH_CLK, LOW);
    digitalWrite(PIN_TOUCH_DIN, (cmd >> i) & 1);
    delayMicroseconds(2);
    digitalWrite(PIN_TOUCH_CLK, HIGH);
    delayMicroseconds(2);
  }
  for (int i = 0; i < 16; i++) {
    digitalWrite(PIN_TOUCH_CLK, LOW);
    delayMicroseconds(2);
    digitalWrite(PIN_TOUCH_CLK, HIGH);
    v = (v << 1) | (digitalRead(PIN_TOUCH_DOUT) ? 1 : 0);
    delayMicroseconds(2);
  }
  digitalWrite(PIN_TOUCH_CS, HIGH);
  return v >> 3;  // 12 значащих бит
}

float norm(uint16_t raw, int16_t lo, int16_t hi) {
  if (raw <= lo) return 0.0f;
  if (raw >= hi) return 1.0f;
  return (float)(raw - lo) / (float)(hi - lo);
}

void drawStatus() {
  if (!s_ok) return;
  s_tft.setTextWrap(false);
  s_tft.fillRect(0, 30, s_w, s_h - 30, ST77XX_BLACK);
  s_tft.setTextSize(2);
  s_tft.setTextColor(ST77XX_WHITE, ST77XX_BLACK);
  s_tft.setCursor(8, 40);
  s_tft.print(s_line[0]);
  s_tft.setTextColor(ST77XX_CYAN, ST77XX_BLACK);
  s_tft.setCursor(8, 70);
  s_tft.print(s_line[1]);
  s_tft.setTextColor(ST77XX_GREEN, ST77XX_BLACK);
  s_tft.setCursor(8, 100);
  s_tft.print(s_line[2]);
  s_tft.setTextSize(1);
  s_tft.setTextColor(0x8410 /* серый */, ST77XX_BLACK);
  s_tft.setCursor(8, s_h - 12);
  s_tft.printf("bright %u%%  rot %u  mirror %s/%s", (unsigned)s_bright, (unsigned)s_rot,
               s_mx ? "x" : "-", s_my ? "y" : "-");
}

void drawHeader() {
  s_tft.fillRect(0, 0, s_w, 26, 0x1C13 /* тёмно-синий */);
  s_tft.setTextSize(2);
  s_tft.setTextColor(ST77XX_WHITE, 0x1C13);
  s_tft.setCursor(6, 5);
  s_tft.print("START v" START_VERSION);
  s_tft.setTextSize(1);
  s_tft.setCursor(s_w - 116, 9);
  s_tft.setTextColor(ST77XX_CYAN, 0x1C13);
  s_tft.print(START_BOARD_NAME);
}

}  // namespace

namespace display_mod {

bool begin() {
  pinMode(PIN_TOUCH_CS, OUTPUT);
  digitalWrite(PIN_TOUCH_CS, HIGH);
  pinMode(PIN_TOUCH_CLK, OUTPUT);
  pinMode(PIN_TOUCH_DIN, OUTPUT);
  digitalWrite(PIN_TOUCH_CLK, LOW);
  pinMode(PIN_TOUCH_DOUT, INPUT);
  pinMode(PIN_TOUCH_IRQ, INPUT);  // внешняя подтяжка на плате CYD

  s_backlightPwmReady = ledcAttach(PIN_TFT_BL, TFT_BL_FREQ, TFT_BL_RES);
  s_bright = clampU8(storage::getInt("tft_br", TFT_DEFAULT_BRIGHTNESS), 0, 100);
  s_rot = clampU8(storage::getInt("tft_rot", TFT_DEFAULT_ROTATION), 0, 3);
  s_mx = storage::getBool("tft_mx", false);
  s_my = storage::getBool("tft_my", false);
  applyBrightness();

  s_hspi.begin(PIN_TFT_SCLK, PIN_TFT_MISO, PIN_TFT_MOSI, PIN_TFT_CS);
  s_tft.init(TFT_WIDTH, TFT_HEIGHT, SPI_MODE0);
  s_tft.setSPISpeed(40000000);
  s_tft.setRotation(s_rot);
  s_tft.fillScreen(ST77XX_BLACK);
  s_w = s_tft.width();
  s_h = s_tft.height();
  s_ok = true;
  drawHeader();
  s_statusChanged = true;
  return true;
}

bool enabled() { return s_ok; }

void loop() {
  if (!s_ok) return;
  uint32_t now = millis();
  if (s_statusChanged && (int32_t)(now - s_testUntil) >= 0) {
    s_statusChanged = false;
    drawStatus();
  }
}

void setBrightness(uint8_t pct) {
  s_bright = clampU8(pct, 0, 100);
  storage::setInt("tft_br", s_bright);
  if (s_ok) applyBrightness();
  s_statusChanged = true;
}

uint8_t brightness() { return s_bright; }

void setRotation(uint8_t r) {
  s_rot = clampU8(r, 0, 3);
  storage::setInt("tft_rot", s_rot);
  if (s_ok) {
    s_tft.setRotation(s_rot);
    s_w = s_tft.width();
    s_h = s_tft.height();
    s_tft.fillScreen(ST77XX_BLACK);
    drawHeader();
    s_statusChanged = true;
  }
}

uint8_t rotation() { return s_rot; }

void setMirror(bool x, bool y) {
  s_mx = x;
  s_my = y;
  storage::setBool("tft_mx", s_mx);
  storage::setBool("tft_my", s_my);
  s_statusChanged = true;
}

bool mirrorX() { return s_mx; }
bool mirrorY() { return s_my; }

void drawTestPattern() {
  if (!s_ok) return;
  s_testUntil = millis() + 10000;

  s_tft.fillScreen(ST77XX_BLACK);
  // рамка
  s_tft.drawRect(0, 0, s_w, s_h, ST77XX_WHITE);
  s_tft.drawRect(1, 1, s_w - 2, s_h - 2, ST77XX_WHITE);

  // полосы основных цветов
  const uint16_t colors[] = {ST77XX_RED, ST77XX_GREEN, ST77XX_BLUE, ST77XX_YELLOW, ST77XX_CYAN, ST77XX_MAGENTA, ST77XX_WHITE};
  const int bars = sizeof(colors) / sizeof(colors[0]);
  int bw = s_w / bars;
  for (int i = 0; i < bars; i++) {
    s_tft.fillRect(i * bw, 4, bw, 18, colors[i]);
  }

  // сетка с шагом 40 px
  for (int x = 40; x < s_w; x += 40) s_tft.drawFastVLine(x, 26, s_h - 30, 0x39E7);
  for (int y = 66; y < s_h; y += 40) s_tft.drawFastHLine(0, y, s_w, 0x39E7);

  // окружности и перекрестие в центре
  int cx = s_w / 2, cy = s_h / 2;
  s_tft.drawCircle(cx, cy, 40, ST77XX_WHITE);
  s_tft.drawCircle(cx, cy, 5, ST77XX_RED);
  s_tft.drawFastHLine(0, cy, s_w, ST77XX_WHITE);
  s_tft.drawFastVLine(cx, 0, s_h, ST77XX_WHITE);

  s_tft.setTextSize(2);
  s_tft.setTextColor(ST77XX_BLACK, ST77XX_WHITE);
  s_tft.setCursor(8, s_h - 22);
  s_tft.printf("TEST %ux%u r=%u mx=%d my=%d", (unsigned)s_w, (unsigned)s_h, (unsigned)s_rot,
               (int)s_mx, (int)s_my);
}

void setStatus(const String& line1, const String& line2, const String& line3) {
  if (line1 == s_line[0] && line2 == s_line[1] && line3 == s_line[2]) return;
  s_line[0] = line1;
  s_line[1] = line2;
  s_line[2] = line3;
  s_statusChanged = true;
}

bool touchPressed() { return s_ok && digitalRead(PIN_TOUCH_IRQ) == LOW; }

bool readTouch(uint16_t& x, uint16_t& y) {
  if (!touchPressed()) return false;

  uint16_t rx = xptTransfer(0xD0);
  uint16_t ry = xptTransfer(0x90);
  rx = xptTransfer(0xD0);
  ry = xptTransfer(0x90);
  if (rx == 0 || ry == 0) return false;  // шум / отпущен

  float nx = norm(rx, TOUCH_RAW_X_MIN, TOUCH_RAW_X_MAX);
  float ny = norm(ry, TOUCH_RAW_Y_MIN, TOUCH_RAW_Y_MAX);
  if (s_mx) nx = 1.0f - nx;
  if (s_my) ny = 1.0f - ny;

  float fx, fy;
  switch (s_rot) {
    case 0: fx = nx; fy = ny; break;
    case 1: fx = ny; fy = 1.0f - nx; break;
    case 2: fx = 1.0f - nx; fy = 1.0f - ny; break;
    default: fx = 1.0f - ny; fy = nx; break;
  }
  x = (uint16_t)(fx * (float)(s_w - 1));
  y = (uint16_t)(fy * (float)(s_h - 1));
  return true;
}

}  // namespace display_mod
