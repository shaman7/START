# CHANGELOG

## 0.4.0 — 2026-12-27
- Добавлена HTTP Basic-аутентификация для панели, assets, API и OTA; учётные данные вынесены в локальный project_secrets.h (игнорируется Git).
- Удалён неиспользуемый WebSocket-контракт; статус читается через HTTP polling.
- Первоначальный выбор лучшей сохранённой Wi-Fi сети переведён на асинхронное сканирование.
- Добавлено восстановление STA при работающей резервной AP; после подключения AP отключается.
- Имя устройства сохраняется в NVS.
- Версия синхронизирована в профилях PlatformIO и веб-оболочке; README обновлён.

## 0.3.1 — 2026-12-27
- Сканирование Wi-Fi полностью вынесено из async-обработчика `/api/wifi/scan` в `loop()` (неблокирующий `WiFi.scanNetworks(true, true)` + `lastScanJson`).
- Добавлены подробные `[SCAN]` логи в UART (`115200`).
- Веб-панель упрощена до минимального ядра: **Обзор**, **Сеть**, **Система** (удалены демо-заглушки).
- Название платы (`START_BOARD_NAME`) передаётся динамически через `/api/status` (`ESP32-C3` / `ESP32-2432S028`).
- Увеличена скорость прошивки `upload_speed = 921600`.
- Добавлен `archive_firmware.py` — автоматически сохраняет полный ZIP-архив исходников проекта в `archive/START_v<version>.zip` после каждой сборки.

## 0.3.0 — 2026-12-27
- Добавлено сканирование Wi-Fi сетей (`GET /api/wifi/scan`) и форма настройки SSID/пароля на вкладке **Сеть**.
- Добавлено хранение до 5 сохранённых Wi-Fi сетей в NVS (`wifi_list`) с автовыбором доступной сети с лучшим RSSI при старте.
- Добавлены endpoints `GET /api/wifi/saved` и `POST /api/wifi/delete`, а также список сохранённых сетей в веб-панели.
- В настройки MQTT добавлено поле **Базовый топик** (`shaman/<имя_устройства>`) с автоподстановкой имени устройства.

## 0.2.0 — 2026-12-27
- Добавлено окружение `esp32-2432s028` (CYD — Cheap Yellow Display, ILI9341 320×240 + XPT2046) в `platformio.ini` с параметрами из `BMS-CYD`.
- Добавлен опциональный модуль дисплея (`src/display_tft.h`, `src/display_tft.cpp`, флаг `START_ENABLE_TFT_DISPLAY`) с неблокирующим выводом режима Wi-Fi, SSID, IP, RSSI, свободного heap, uptime и версии прошивки.
- В `statusJson()` добавлено поле `display_enabled`.
- Веб-панель переведена с LittleFS на встраивание в прошивку: добавлен `gzip_assets.py` и `board_build.embed_txtfiles` для `data/index.html.gz`, `data/style.css.gz`, `data/app.js.gz` (папка `data/` сохранена для локального превью).

## 0.1.1 — 2026-12-27
- Вынесен `ESP.restart()` из обработчиков `ESPAsyncWebServer` (`/api/reboot`, `/api/ota`) в `loop()` через `scheduleReboot()`.
- Добавлен обработчик `POST /api/config` для обновления `device_name`.
- Удалён неиспользуемый макрос `START_WS_PORT` из `include/project_config.h`.
- Исправлен лишний `</div>` в `data/index.html` и дублирующийся обработчик `#toggleWifi` в `data/app.js`.
- Добавлены проектные правила и навыки (`.agents/rules/start-esp32.md`, `release-version`, `add-module`).

## 0.1.0 — 2026-12-26
- Создан Проект 18 — START.
- Добавлен адаптивный браузерный Demo Mode: Overview, Network, Modules, Logs, Settings, Maintenance.
- Добавлены мобильная шторка, сворачиваемая боковая панель, fullscreen и переключение mobile/desktop preview.
- Добавлена симуляция Wi-Fi, MQTT, BLE, OTA, reboot и системных событий.
- Добавлен первый ESP32-C3 PlatformIO каркас: Wi-Fi reconnect, fallback AP, LittleFS, REST API, WebSocket, OTA upload.
- Секреты не включены в репозиторий; реальные аппаратные испытания не выполнялись.
