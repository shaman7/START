# START — ESP32 Firmware Core

**Версия:** 0.8.1  
**Назначение:** минимальное ядро ESP32 с Wi-Fi provisioning, Web UI, Web OTA и ArduinoOTA.  
**Профили:** ESP32-C3, ESP32-2432S028 (CYD), ESP32-S3-WROOM-1 N16R8.

## Состав ядра

- Wi-Fi STA + Setup AP, хранение до 5 сетей в NVS, восстановление подключения.
- HTTP Web UI и API с HTTP Basic Authentication.
- Web OTA через загрузку `.bin` в браузере.
- ArduinoOTA по локальной сети с отдельным паролем.
- Device Info: плата, версия, uptime, heap, сеть и отдельная проверка внешней доступности.
- Recovery Mode после трёх подряд аварийных перезапусков (watchdog/panic/brownout); необязательные модули в этом режиме не запускаются.
- Web assets встраиваются в прошивку в gzip-виде.

В Lean Core не входят MQTT, BLE, ESP-NOW и датчики. Для `esp32-cyd` доступен отдельный `tft_display` module с TFT_eSPI, QR Setup AP и экранным Wi-Fi provisioning. Модуль не компилируется для C3/S3.

## State Machine и события модулей

Ядро публикует события жизненного цикла через `include/start_events.h`:

- `onBoot` — запуск ядра;
- `onConnecting` — начало подключения к SSID;
- `onApStarted` — Setup AP поднята; доступны SSID, пароль и IP;
- `onConnected` — STA подключилась; доступны SSID и IP;
- `onDisconnected` — потеря STA;
- `onStateChanged` — любое изменение состояния.

Состояния Wi-Fi: `UNKNOWN`, `BOOT`, `CONNECTING`, `AP_MODE`, `AP_STA_CONNECTING`, `CONNECTED`, `DISCONNECTED`. Recovery Mode — отдельное состояние загрузки Core, а не разновидность Wi-Fi provisioning.

Модули подписываются через `StartEvents::subscribe()`. Реестр фиксированный (до 8 подписчиков), без динамического выделения памяти. Callbacks синхронные; строки события действительны только во время callback. Пароль Setup AP передаётся callback `onApStarted`; его нельзя отдавать через API. Для плат без дисплея пароль выводится в Serial при запуске Setup AP.

Browser Builder может сгенерировать `startRegisterModules()`. Ядро вызывает этот слабый hook до события `onBoot`; функция регистрирует callbacks включённых модулей. Если hook не определён, Core работает самостоятельно. Конкретные модули и их библиотеки не подключаются напрямую из `main.cpp`.

Setup AP всегда работает в режиме `WIFI_AP_STA`, в том числе при первом запуске без сохранённых сетей. Когда одновременно активны AP и попытка STA-подключения, State Machine отражает это отдельным состоянием `AP_STA_CONNECTING`. Это сохраняет точку доступа для телефона и позволяет модулю выполнять Wi-Fi scan параллельно с AP.

### TFT для CYD

Модуль `modules/tft_display` подключается только в профиле `esp32-cyd`. Дисплейный backend использует тот же TFT_eSPI профиль, что и рабочий проект BMS-CYD:

- Контроллер ILI9341_2, геометрия 320×240, landscape rotation 1.
- TFT: MOSI=13, SCLK=14, CS=15, DC=2, RST=-1, подсветка GPIO21.
- SPI: 27 MHz запись / 20 MHz чтение.
- XPT2046: CS=33, IRQ=36, CLK=25, MOSI=32, MISO=39; bit-bang чтение и калибровка перенесены из BMS-CYD.

Настройки TFT_eSPI задаются build flags только в environment `esp32-cyd` и повторяют рабочую конфигурацию BMS-CYD. Для CYD закреплена платформа `espressif32@6.6.0` (Arduino-ESP32 2.x), поскольку TFT_eSPI 2.5.x использует старые определения SPI Host; C3/S3 остаются на общей платформе проекта.

Setup AP использует уникальный для каждой платы пароль: SHA-256 от локального секрета `START_AP_PASSWORD` и MAC-адреса. Получается 20-символьный hex-пароль, стабильный между перезапусками этой платы. Он показывается на CYD/QR и в Serial для плат без дисплея. Пароль не возвращается через Web API. QR generator — встроенный Nayuki QR Code generator (C, MIT). Core использует только Event API и `start_wifi_service.h`.

**Аппаратная проверка этой ревизии ещё не выполнена.** Профиль перенесён из рабочего BMS-CYD, но ориентацию, изображение и touch необходимо подтвердить на физической CYD. Платы с ST7789 требуют отдельного профиля.

## Режимы запуска

- **Setup Mode:** первый запуск без сохранённых сетей или восстановление связи; защищённая WPA2 точка `START-SETUP`, captive DNS и страница настройки.
- **Normal Mode:** обычное подключение STA, Web UI/API с Basic Auth, Web OTA и ArduinoOTA.
- **Recovery Mode:** после трёх подряд reset-причин watchdog/panic/brownout. Core не запускает подключение к сохранённой STA и пропускает регистрацию обычных функциональных модулей. Если плата поддерживает recovery-safe display hook, загружается только экран восстановления: на CYD он показывает QR и пароль Setup AP; на платах без дисплея пароль доступен в Serial. Доступна защищённая точка Setup AP и отдельная страница `/recovery` с авторизованным Web OTA и ручным сбросом счётчика для повторной попытки обычного запуска. Успешный обычный запуск помечается через 60 секунд стабильной работы.

Для обнаружения зависания основного loop включён task watchdog. На ESP-IDF 5.x он настраивается на 30 секунд; на CYD-профиле с ESP-IDF 4.x используется timeout, с которым watchdog уже собран в Arduino SDK (API этой версии не позволяет безопасно перенастроить уже инициализированный TWDT). Три последовательных watchdog/panic/brownout reset фиксируются в NVS и защёлкивают Recovery Mode; отключение питания или обычная программная перезагрузка не снимают защёлку. Она сбрасывается только после успешного Web OTA либо явной команды повторного запуска. Recovery Mode не является защитой от всех аппаратных неисправностей: питание и сама плата требуют отдельной диагностики.

## Профили PlatformIO

| Environment | Плата | Flash | OTA |
|---|---|---:|---|
| `esp32-c3` | ESP32-C3 DevKit | 4 MB | 2 слота |
| `esp32-cyd` | ESP32-2432S028 | 4 MB | 2 слота |
| `esp32-s3` | ESP32-S3-WROOM-1 N16R8 | 16 MB | 2 слота |

Старое имя окружения `esp32-2432s028` сохранено как совместимый alias.

## Секреты

При первой сборке PlatformIO автоматически создаёт локальный `include/project_secrets.h` с уникальными случайными секретами. Ручной запуск PowerShell-скрипта больше не требуется. Если файл уже существует, он не перезаписывается. Логин и пароли Web UI/ArduinoOTA хранятся в этом файле — откройте его локально и сохраните значения в менеджере паролей.\n\nДополнительно можно создать секреты заранее (Windows PowerShell):

```powershell
.\tools\prepare-local-secrets.ps1
```

Скрипт генерирует криптографически случайные значения, создаёт `include/project_secrets.h`, выводит логин/пароли Web UI и ArduinoOTA для сохранения в менеджере паролей. Файл не перезаписывается, если уже существует. Фактический пароль Setup AP вычисляется индивидуально для каждой платы и показывается на CYD/Serial.

При ручной настройке скопировать `include/project_secrets.h.example` в `include/project_secrets.h` и задать собственные значения:

- `START_AP_PASSWORD` — локальный секрет-ключ для получения уникального пароля Setup AP (минимум 8 символов);
- HTTP Basic Auth user/password — пароль минимум 12 символов;
- ArduinoOTA password — минимум 12 символов;
- `START_SECRETS_CONFIGURED = 1`.

`project_secrets.h` исключён из Git. Не помещать реальные пароли в коммиты, README или чат.

HTTP Basic Auth не шифрует HTTP-трафик. Не публиковать панель или Web OTA в интернет; использовать только доверенную локальную сеть либо VPN/HTTPS-шлюз.

## Сборка и загрузка

USB:

```bash
pio run -e esp32-c3
pio run -e esp32-cyd
pio run -e esp32-s3
pio run -e esp32-c3 -t upload
```

Web OTA: открыть IP устройства в браузере, авторизоваться и загрузить firmware `.bin`.

ArduinoOTA через PlatformIO (пароль должен совпадать с `START_ARDUINO_OTA_PASSWORD`):

macOS/Linux:
```bash
export START_ARDUINO_OTA_PASSWORD="your-device-ota-password"
pio run -e esp32-c3-ota -t upload --upload-port 192.168.1.50
```

Windows PowerShell:
```powershell
$env:START_ARDUINO_OTA_PASSWORD = "your-device-ota-password"
pio run -e esp32-c3-ota -t upload --upload-port 192.168.1.50
```

Для других плат заменить environment на `esp32-cyd-ota` или `esp32-s3-ota`.

## Первый запуск

1. Создать локальный `include/project_secrets.h`.
2. Загрузить прошивку по USB.
3. При отсутствии сохранённой Wi-Fi сети устройство поднимет защищённую AP `START-SETUP`. Пароль будет показан на CYD/QR или в Serial (115200).
4. Подключиться к AP. Captive portal откроет страницу настройки; если телефон не открыл её автоматически, перейти на `http://192.168.4.1/setup`.
5. Выбрать сеть или ввести SSID и пароль. START проверит подключение, и только после успеха сохранит новые данные. При ошибке старые credentials останутся в NVS.
6. После успешной проверки Setup AP отключится (через короткое окно подтверждения). Панель устройства затем доступна по IP с HTTP Basic Auth.
7. Web OTA доступен из раздела «Система»; ArduinoOTA активируется автоматически при подключении к STA.

## API

Панель и рабочие API требуют HTTP Basic Authentication. Ограниченные provisioning-маршруты без Basic Auth принимают запросы только если соединение адресовано локальному IP точки Setup AP и клиент находится в её подсети; запросы через STA/LAN отклоняются даже при активном режиме AP+STA. Сам доступ к точке настройки защищён уникальным WPA2-паролем. Сборка также отклоняет нетронутые example-секреты; при ошибке SHA-256 derivation Setup AP не запускается с резервным общим паролем.

- `GET /api/status` — состояние, версия, uptime, heap, Wi-Fi, `recovery_mode`, счётчик аварийных запусков, отдельный статус внешней TCP-проверки доступности интернета и доступность ArduinoOTA.
- `GET /api/setup/status`, `GET /api/setup/scan`, `POST /api/setup/connect` — ограниченный Setup AP provisioning API; доступен только пока активна Setup AP.
- `GET /api/config`, `POST /api/config` — чтение/изменение имени устройства.
- `GET /api/wifi/scan` — асинхронное сканирование.
- `GET /api/wifi/saved`, `POST /api/wifi`, `POST /api/wifi/delete` — сохранённые сети.
- `POST /api/ota` — Web OTA multipart upload.
- `POST /api/reboot` — перезагрузка.
- `GET /recovery`, `POST /api/recovery/retry` — авторизованная страница и сброс счётчика Recovery Mode; доступны только при активном Recovery Mode.

## Partition layout

Профили используют отдельные таблицы разделов с двумя OTA app slots. Это обязательное условие для безопасного обновления прошивки по OTA. Для 4 MB и 16 MB используются разные CSV.

## Проверки v0.8.1

- Host compile and behavior test for the event dispatcher (GNU C++11): PASS.
- GitHub Actions: ручной запуск; матрица C3/CYD/S3. Автоматический запуск и публикация firmware artifacts отключены.
- PlatformIO build for this revision: NOT RUN in this session.
- Recovery Mode reset-cycle behavior, provisioning rollback and real OTA: NOT TESTED on hardware.

### Hardware acceptance gate — ESP32-C3, CYD and ESP32-S3

Before marking Core complete, run on each physical board:

1. Clean start without saved Wi-Fi credentials; confirm Setup AP is visible at `192.168.4.1`.
2. While connected to Setup AP, scan nearby networks; confirm AP stays available during scanning.
3. Save the target network; confirm STA connects, Setup AP shuts down, and the device reconnects after reboot.
4. Upload a firmware image using Web OTA; confirm reboot, new version, and normal startup.
5. Upload another firmware image using ArduinoOTA; confirm reboot and normal startup.
6. Repeat updates to confirm OTA slot switching and rollback metadata behave correctly.
7. Record final `.bin` size. Each 4 MB app slot is `0x1D0000` bytes (1.8125 MiB); the firmware must remain below that limit with margin.

Record board, firmware SHA/version, upload method, slot/binary size and result. Do not mark hardware verified from CI alone.


### TFT module acceptance

- CI builds C3/S3 without TFT libraries; CYD build includes `tft_display`.
- QR encoding and touch interaction require physical CYD + smartphone validation.
- Wi-Fi scan is asynchronous; AP is not explicitly disabled. Radio airtime can briefly increase latency.
- RUNNING screen has a Wi-Fi shortcut that starts Setup AP without deleting saved credentials.
