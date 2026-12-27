# Changelog

## 0.9.1 — Web UI redesign (2026-12-27)
- Reworked the START web interface using the compact ESP-Start v0.5.1 visual direction.
- Reorganized navigation into Overview, Modules, Service and Settings.
- Added settings groups inspired by BMS-CYD: Network, TFT, System, Interface and Help.
- Connected Wi-Fi scan/save/delete, device configuration, TFT settings, OTA and reboot to existing START API endpoints.
- Added live device diagnostics and explicit module availability states; BLE/MQTT remain unavailable until real modules are enabled.
- Corrected the fallback firmware version to 0.9.1.
- Browser-session activity log is explicitly distinguished from the ESP32 serial log.

Validation: PlatformIO build and physical CYD test not run.
