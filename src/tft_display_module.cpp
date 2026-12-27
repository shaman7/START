#include "project_config.h"
#if START_ENABLE_TFT_DISPLAY
#include "../modules/tft_display/tft_module.cpp"
#include "../modules/tft_display/ui_screens.cpp"
#include "../modules/tft_display/ui_wifi_kb.cpp"
void startRegisterModules() { tftModuleRegister(); }
#endif
