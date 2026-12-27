# CHANGELOG

## 0.8.2 — 2026-12-27
- Temporarily removed all passwords for hardware bring-up: open Setup AP, unauthenticated Web UI/API/Web OTA/Recovery, and passwordless ArduinoOTA.
- Removed the local secrets header requirement and automatic secret generation from the PlatformIO build.
- CYD Setup QR now encodes an open Wi-Fi network and the screen shows OPEN security instead of an AP password.
- Kept the home Wi-Fi password field: it is only used when the user chooses to connect the board to their router.
- This is an intentionally insecure debug-only configuration; restore access controls before deployment.

## 0.8.1 — 2026-12-27
- Fixed first-build failure in VS Code / PlatformIO: the pre-build script now creates ignored local credentials automatically when `include/project_secrets.h` is missing.
- Generated credentials use Python's cryptographically secure `secrets` module and are unique per local project copy; an existing secrets file is never overwritten.
- Made the firmware version build flag authoritative instead of redefining it in `project_config.h`.
- Corrected the CYD 4 MB and S3 16 MB partition subtype to `spiffs` for the pinned ESP-IDF 4.4 toolchain while preserving the partition name, offsets and sizes.

# CHANGELOG

## 0.8.0 — 2026-12-27
- Added a task watchdog and persistent crash-loop guard (30 seconds on ESP-IDF 5.x; the CYD ESP-IDF 4.x profile retains its SDK-configured timeout). Three consecutive watchdog/panic/brownout resets latch Recovery Mode across power cycles; normal feature modules and STA startup are skipped, while the CYD recovery-safe display hook can still show the AP QR/password. The latch clears only after Web OTA succeeds or the user explicitly retries normal boot.
- Added authenticated Recovery page with Web OTA and an explicit retry-normal-boot action. A normal boot is marked healthy after 60 seconds; successful Web OTA clears the previous crash counter.
- Wi-Fi credentials are tested before being committed to NVS; failed attempts retain the previous saved networks.
- Corrected Web UI feedback so it reports provisioning as a test until the new network has actually connected.
- GitHub Actions builds are manual-only; removed all firmware bundle/artifact upload steps. CI uses temporary strong credentials and checks C3, CYD and S3 profiles when manually dispatched.
- Hardened Setup AP isolation: unauthenticated provisioning routes accept only requests addressed to the AP local IP from a client in the AP subnet; requests arriving through STA/LAN are rejected during AP+STA operation. Example secrets are rejected at compile time; AP password derivation fails closed instead of falling back to the shared seed.
- Local source ZIP creation excludes local secrets and firmware binary/debug outputs.

## 0.7.0 — 2026-12-27
- Wi-Fi provisioning now tests candidate credentials before committing them to NVS; failed attempts retain previous saved networks and restore the previous connection.
- Added password-protected Setup AP portal with captive DNS redirect, network scan and mobile-first credential form; setup routes are available only while Setup AP is active.
- Setup AP password is derived per board from the local secret seed and ESP32 MAC; shown on CYD/QR and Serial, never exposed by Web API.
- Added separate internet reachability status using a periodic outbound TCP probe; Wi-Fi association and internet access are reported independently.
- Setup AP remains available briefly after successful provisioning so the phone can receive the final connection status.
- The initial CI workflow temporarily built only CYD and generated a USB flash artifact; this was superseded in 0.8.0 by manual-only builds without uploaded firmware artifacts.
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
