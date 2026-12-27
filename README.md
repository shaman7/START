# Проект 18 — START
Universal ESP32 Firmware + Web Control Center

**Версия:** 0.4.0  
**Статус:** укреплённое ядро; требуется сборка и аппаратная проверка.  
**Профили:** ESP32-C3 Mini и ESP32-2432S028 (CYD).

## Состав
- src/main.cpp — Wi-Fi STA/AP manager, HTTP API, OTA, reboot, авторизация.
- include/project_config.h — общие параметры и проверки конфигурации.
- include/project_secrets.h.example — пример локальных секретов.
- data/ — веб-панель и локальный Demo Mode.
- gzip_assets.py — сжатие web assets перед сборкой.
- archive_firmware.py — ZIP исходников после успешной компиляции.

## Первичная настройка секретов
Перед сборкой скопируйте include/project_secrets.h.example в include/project_secrets.h и задайте уникальный пароль точки доступа (минимум 8 символов), имя пользователя HTTP и уникальный пароль HTTP (минимум 12 символов), затем установите START_SECRETS_CONFIGURED в 1. Пока флаг равен 0, сборка намеренно остановится. Файл project_secrets.h исключён из Git. Не публикуйте его и не добавляйте пароли в коммиты. Без этого файла сборка не пройдёт.

**Важно:** используется HTTP Basic Authentication. Она защищает от случайного доступа, но не шифрует трафик. Используйте START только в доверенной локальной сети; не публикуйте HTTP-панель и OTA в интернет. Для недоверенной сети требуется HTTPS/VPN.

## Сборка
pio run -e esp32-c3
pio run -e esp32-2432s028

После успешной сборки PlatformIO создаёт archive/START_v0.4.0.zip. Папки .pio, .git, archive и сгенерированные .gz не включаются.

## Wi-Fi Manager
- До 5 сохранённых сетей в NVS.
- При нескольких сетях выбор лучшей по RSSI выполняется асинхронным сканированием.
- При отсутствии подключения поднимается резервная AP.
- При активной AP устройство периодически сканирует сохранённые сети и восстанавливает STA.
- После успешного STA-подключения резервная AP отключается.
- Имя устройства сохраняется в NVS.

## HTTP API
Все HTTP-маршруты, включая UI, assets, API и OTA, требуют HTTP Basic Authentication.
- GET /api/status — состояние, uptime, heap, RSSI, IP, версия.
- GET /api/config — безопасные настройки без секретов.
- POST /api/config — обновление имени устройства.
- GET /api/wifi/scan — асинхронное сканирование; 202 означает «ещё выполняется», 409 — скан занят выбором сети для подключения.
- GET /api/wifi/saved, POST /api/wifi, POST /api/wifi/delete — сохранённые сети.
- POST /api/reboot — отложенная перезагрузка.
- POST /api/ota — multipart firmware upload.

Статус веб-панель получает через HTTP polling. WebSocket в текущем ядре удалён, поскольку интерфейс его не использует.

## Проверки
- JavaScript syntax: будет проверена отдельно.
- PlatformIO build: NOT RUN до запуска реальной сборки.
- ESP32-C3 / CYD hardware: NOT TESTED.
- OTA и восстановление после потери питания: NOT TESTED.

MQTT, BLE, GPIO и датчики остаются будущими подключаемыми модулями и не считаются реализованными в 0.4.0.
