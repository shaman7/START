# START module API

## Registration lifecycle

Builder-generated projects may define one global registration function:

```cpp
#include "start_events.h"

namespace {
int displayModuleContext = 0;

void displayOnBoot(void*, const StartEvents::Event& event) {
  // Splash screen
}

void displayOnConnecting(void*, const StartEvents::Event& event) {
  // event.ssid
}

void displayOnApStarted(void*, const StartEvents::Event& event) {
  // event.ssid = Setup AP SSID
  // event.password = Setup AP password
  // event.ip = Setup AP address
  // Render a QR payload such as WIFI:T:WPA;S:<ssid>;P:<password>;;
}

void displayOnConnected(void*, const StartEvents::Event& event) {
  // event.ssid and event.ip
}

void displayOnDisconnected(void*, const StartEvents::Event&) {
  // Show reconnect state
}
}  // namespace

void startRegisterModules() {
  StartEvents::Subscriber display{};
  display.context = &displayModuleContext;
  display.onBoot = displayOnBoot;
  display.onConnecting = displayOnConnecting;
  display.onApStarted = displayOnApStarted;
  display.onConnected = displayOnConnected;
  display.onDisconnected = displayOnDisconnected;
  StartEvents::subscribe(display);
}
```

Core calls the weak `startRegisterModules()` hook before publishing `onBoot`. If no module implementation defines the hook, the firmware remains a standalone Lean Core.

Recovery Mode uses a separate optional weak hook, `startRegisterRecoveryModules()`. Only modules explicitly registered there are loaded during recovery; this hook must contain recovery-safe diagnostics/display components only. The CYD TFT module registers itself through both hooks so the recovery AP password and QR remain visible, while normal feature modules are skipped.

## Event contract

- Callbacks are synchronous and run in the context that emits the event (currently `setup()` or `loop()`).
- Event strings are borrowed pointers and are valid only for the duration of the callback. Copy them if the module needs to retain them.
- The AP password is available only in the internal `onApStarted` event. Never log it, expose it through Web API, or persist a second copy.
- The subscriber registry has a fixed capacity of 8 and performs no dynamic allocation.
- Use a unique, stable non-null `context` pointer per subscriber. `subscribe()` returns false if the registry is full or that context is already registered.
- Keep callbacks short and non-blocking. Display refresh, QR generation, and other long work should be scheduled by the module's own loop/task rather than blocking Core callbacks.

## Wi-Fi state model

`UNKNOWN → BOOT → CONNECTING → CONNECTED`

Fallback/setup path:

`BOOT / CONNECTING → AP_MODE → AP_STA_CONNECTING → CONNECTED`

Connection loss:

`CONNECTED → DISCONNECTED → CONNECTING` (or `AP_MODE → AP_STA_CONNECTING` while Setup AP stays active).

Setup AP always uses `WIFI_AP_STA`, allowing station scans while the AP remains available. A module must not change the global Wi-Fi mode itself; Core owns Wi-Fi lifecycle and recovery.

## CYD TFT module direction

Implement the future CYD display as an independent module subscribing to the event API. Planned screens: Splash → connecting/status → Setup AP QR → operational dashboard. LovyanGFX is the preferred candidate for the new module. The existing TFT_eSPI prototype is not part of the supported Lean Core and must not be enabled until its ESP-IDF compatibility and CYD pin configuration are separately validated.


## Wi-Fi provisioning service

Include `start_wifi_service.h` from a module. `startWifiSaveAndConnect(ssid, password)` validates and queues a request; Core writes credentials to NVS and initiates STA connection from its main loop. Password may be empty for open networks or 8–63 bytes for WPA/WPA2. `startWifiClearAndStartAp()` clears stored networks and starts Setup AP. `startWifiStartAp()` starts Setup AP while preserving stored credentials and the active STA connection. `startWifiGetState()` returns the last Event API state. These functions do not expose Core storage or internal Wi-Fi variables.

## CYD TFT module

`modules/tft_display/module.json` declares `esp32-cyd` compatibility only. `tftModuleRegister()` subscribes to `StartEvents` and starts a module-owned FreeRTOS task. Event callbacks only copy event data to a queue; display drawing, touch polling and asynchronous Wi-Fi scan run in the module task. QR payload uses Wi-Fi standard escaping. The module never prints AP credentials to Serial.
