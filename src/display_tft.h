#pragma once
#include <Arduino.h>
#include "project_config.h"

#if START_ENABLE_TFT_DISPLAY

struct DisplayStatus {
  String device;
  String version;
  String mode;
  String ssid;
  String ip;
  bool wifiConnected;
  int32_t rssi;
  uint32_t heapFree;
  unsigned long uptimeMs;
};

void displayInit();
void displayUpdate(const DisplayStatus& st);

#else

inline void displayInit() {}

#endif
