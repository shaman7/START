// sys.h — системные хуки, которые web_server вызывает, а main.cpp реализует
// (системное состояние, отложенная перезагрузка, factory reset).
#pragma once
#include <Arduino.h>

namespace sys {

bool recoveryMode();
uint32_t bootFailures();
bool arduinoOtaReady();
const char* resetReasonName();        // "poweron" | "sw" | ... | "unknown"

void requestReboot(uint32_t delayMs);  // перезагрузка через delayMs мс (loop)
void requestFactoryReset();            // очистка NVS + перезагрузка (loop)

}  // namespace sys
