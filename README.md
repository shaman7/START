# START

**Версия:** 0.9.0  
**Плата:** ESP32-2432S028 CYD, ILI9341 320×240  
**Назначение:** стартовая прошивка и базовая основа для отдельных ESP32-проектов.

## Базовые возможности

- Wi-Fi STA, открытая Setup AP и Recovery Mode.
- До 5 сохранённых Wi-Fi профилей, сканирование и проверка новых учётных данных до сохранения.
- Web UI, API, Web OTA и ArduinoOTA без пароля.
- TFT ILI9341 и сенсор XPT2046.
- Настройка яркости TFT из веба (применяется сразу).
- Настройка ориентации TFT из веба (сохранение в NVS, применение после автоматической перезагрузки).
- Диагностика ESP32: модель, ревизия, размер Flash, текущая и минимальная свободная RAM, uptime, Wi-Fi, Recovery.
- Имя устройства с сохранением в NVS.

## Веб-интерфейс

- **Обзор:** состояние сети, память, uptime, IP, интернет и OTA.
- **Сеть:** сканирование, подключение, список сохранённых сетей и удаление профилей.
- **Дисплей:** яркость и ориентация CYD.
- **Система:** имя устройства, Web OTA, перезагрузка и диагностика.

BLE, MQTT, режимы BMS и параметры аккумулятора не включены в базовое ядро. Они должны подключаться отдельными проектными модулями, которые добавят собственные настройки и API. START не показывает фиктивные переключатели для отсутствующих модулей.

## Сборка

```bash
pio run -e esp32-cyd
```

Загрузка по USB:

```bash
pio run -e esp32-cyd -t upload
```

Монитор порта:

```bash
pio device monitor -b 115200
```

## Первый запуск

1. Загрузить прошивку на CYD.
2. Подключиться к открытой точке `START-SEED`.
3. Открыть `http://192.168.4.1`.
4. Веб-интерфейс и OTA не требуют входа или пароля.

Пароль домашней Wi-Fi сети вводится только для подключения к защищённой сети. Это не пароль START и не защита веб-панели. Setup AP открытая — использовать её только для локальной настройки.

## Аппаратный профиль CYD

| Узел | Настройка |
|---|---|
| TFT | ILI9341, 320×240 |
| MOSI / SCLK | GPIO13 / GPIO14 |
| CS / DC / RST | GPIO15 / GPIO2 / -1 |
| Backlight | GPIO21, PWM |
| SPI | 27 MHz |
| Touch | XPT2046, CS33, IRQ36, CLK25, MOSI32, MISO39 |

## API настроек

| Метод | Endpoint | Назначение |
|---|---|---|
| GET | `/api/status` | Состояние, диагностика и активные параметры дисплея |
| GET | `/api/config` | Конфигурация устройства и дисплея |
| POST | `/api/config` | `device_name`, `display_brightness` (10–255), `display_rotation` (0–3) |
| GET | `/api/wifi/scan` | Сканирование Wi-Fi |
| GET | `/api/wifi/saved` | Сохранённые сети |
| POST | `/api/wifi` | Проверка и подключение к новой сети |
| POST | `/api/wifi/delete` | Удаление сохранённой сети |
| POST | `/api/ota` | Web OTA |
| POST | `/api/reboot` | Перезагрузка |

## Статус проверки

- Изменения подготовлены в отдельной ветке.
- PlatformIO build: **NOT RUN локально**.
- Проверка на физической CYD: **PENDING**.
- Требуется проверить PWM подсветки, ориентацию TFT и touch после смены ориентации.


## Web UI 0.9.1

The web panel is organized into Overview, Modules, Service and Settings. Settings include Network, TFT, System, Interface and Help. Supported controls use the START API: `/api/status`, `/api/config`, `/api/wifi/scan`, `/api/wifi`, `/api/wifi/saved`, `/api/wifi/delete`, `/api/ota` and `/api/reboot`. BLE and MQTT are shown as unavailable until their firmware modules are actually enabled. The web-session activity panel is not a device Serial log.
