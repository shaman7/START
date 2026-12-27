/* Compile the vendored QR encoder only for the CYD TFT profile. */
#if defined(START_ENABLE_TFT_DISPLAY) && START_ENABLE_TFT_DISPLAY
#include "../modules/tft_display/third_party/qrcodegen.c"
#endif
