# CHANGELOG

## 0.7.0 — 2026-12-27
- Wi-Fi provisioning now tests candidate credentials before committing them to NVS; failed attempts retain previous saved networks and restore the previous connection.
- Added password-protected Setup AP portal with captive DNS redirect, network scan and mobile-first credential form; setup routes are available only while Setup AP is active.
- Setup AP password is derived per board from the local secret seed and ESP32 MAC; shown on CYD/QR and Serial, never exposed by Web API.
- Added separate internet reachability status using a periodic outbound TCP probe; Wi-Fi association and internet access are reported independently.
- Setup AP remains available briefly after successful provisioning so the phone can receive the final connection status.
- CI build matrix temporarily limited to `esp32-cyd` while CYD display orientation is being validated; C3/S3 builds are paused.
- CI-generated test firmware web UI credentials set to `admin` / `admin` as requested (change before exposing the device beyond a trusted local network).
- CYD TFT backend switched from LovyanGFX to the known-good TFT_eSPI profile from BMS-CYD: ILI9341_2, 320x240, pins 13/14/15/2, 27 MHz.
- TFT_eSPI setup is defined by CYD-only build flags matching BMS-CYD; CYD pins, ILI9341_2, 320x240, fonts and SPI clocks are isolated from C3/S3. CYD uses espressif32@6.6.0 / Arduino-ESP32 2.x for TFT_eSPI 2.5.x compatibility.
- CYD touch input uses the BMS-CYD calibrated XPT2046 bit-bang protocol on GPIO 25/32/39/33/36.
- QR generation remains the vendored Nayuki QR Code generator (C, MIT).
- Physical display, touch and Wi-Fi provisioning validation: PENDING.

## 0.6.0 — 2026-12-27
- Added public start_wifi_service.h: queued Wi-Fi save/connect, credential clearing, non-destructive Setup AP start and state query.
- Added optional tft_display module for esp32-cyd: TFT UI, XPT2046 touch, QR Setup AP, asynchronous Wi-Fi scan and on-screen keyboard.
- Added isolated CYD ILI9341 configuration and touch bit-bang path.
- C3/S3 profiles do not compile TFT module or its libraries.
- QR, touch, Wi-Fi scan and OTA hardware validation were not completed.

## 0.5.0 — 2026-12-27
- Extracted Lean Core: Wi-Fi STA/Setup AP, protected Web UI/API, Web OTA and Device Info.
- Added ArduinoOTA with a separate local password; service starts after STA connection.
- Added ESP32-S3-WROOM-1 N16R8, ESP32-C3 and ESP32-2432S028 CYD profiles.
- Added dual-slot OTA partition tables for 4 MB and 16 MB flash.
- Kept TFT outside the base Core as an optional module.
- Added PlatformIO OTA environments using espota.
- Strengthened HTTP Basic Auth checks for Wi-Fi and configuration body callbacks.
- Extended CI to build three profiles.
- Added independent State Machine / Event API: boot, connecting, AP started, connected, disconnected and state changed.
- Added weak startRegisterModules() hook for registering enabled Builder modules before the boot event.
- Added AP_STA_CONNECTING to represent simultaneous Setup AP availability and STA connection.
- Setup AP uses WIFI_AP_STA even on first boot without saved networks.
- Removed direct TFT API calls from main.cpp; display modules subscribe to Core events.
- Added module contract in MODULE_API.md.
- Hardware tests and real OTA remain required before Core acceptance.

## 0.4.0 — 2026-12-27
- Added HTTP Basic Authentication for panel, assets, API and OTA; credentials moved to local project_secrets.h (gitignored).
- Removed unused WebSocket contract; status uses HTTP polling.
- Initial best-saved-network selection uses asynchronous scanning.
- Added STA recovery while backup AP is active; AP shuts down after connection.
- Device name is stored in NVS.
- Synchronized version across PlatformIO profiles and web shell; updated README.

## 0.3.1 — 2026-12-27
- Moved Wi-Fi scan out of async /api/wifi/scan handler into loop() (non-blocking WiFi.scanNetworks(true, true) + lastScanJson).
- Added detailed [SCAN] UART logs (115200).
- Simplified web panel to Overview, Network and System.
- Added automatic source archive after successful build.

## 0.3.0 — 2026-12-27
- Added Wi-Fi scan and storage for up to five networks in NVS.

## 0.2.0 — 2026-12-27
- Added CYD profile and optional TFT display.
- Embedded web resources in gzip format.

## 0.1.0 — 2026-12-26
- Created initial ESP32-C3 START skeleton and browser preview.
