#pragma once

// Публичный сервис Core для модулей provisioning.
// Функции потокобезопасны: только ставят запрос в очередь, не блокируют Wi-Fi.
enum class StartWifiState : unsigned char {
  UNKNOWN = 0, BOOT, CONNECTING, AP_MODE, AP_STA_CONNECTING, CONNECTED, DISCONNECTED
};

// Сохраняет сеть в NVS и ставит подключение в очередь основного loop().
// SSID: 1..32 байта; пароль: пустой (Open) либо 8..63 байта.
bool startWifiSaveAndConnect(const char* ssid, const char* password);

// Очищает сохранённые Wi-Fi сети и поднимает Setup AP.
bool startWifiClearAndStartAp();

// Запускает Setup AP, сохраняя текущие Wi-Fi credentials и STA-подключение.
bool startWifiStartAp();

// Возвращает последнее опубликованное состояние START Event API.
StartWifiState startWifiGetState();
