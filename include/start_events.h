#pragma once
#include <stddef.h>

namespace StartEvents {

// Состояния ядра. Модули могут наблюдать их через onStateChanged.
enum class State : unsigned char {
  UNKNOWN = 0,
  BOOT,
  CONNECTING,
  AP_MODE,
  AP_STA_CONNECTING,
  CONNECTED,
  DISCONNECTED
};

struct Event {
  State state;
  const char* ssid;      // Временная строка: использовать/копировать внутри callback.
  const char* password;  // Передаётся только внутренним модулям, никогда не логировать.
  const char* ip;
};

// Все callbacks синхронные и вызываются из setup()/loop().
// context позволяет модулю хранить собственное состояние без глобальных зависимостей.
using Callback = void (*)(void* context, const Event& event);

struct Subscriber {
  void* context = nullptr;
  Callback onBoot = nullptr;
  Callback onConnecting = nullptr;
  Callback onApStarted = nullptr;
  Callback onConnected = nullptr;
  Callback onDisconnected = nullptr;
  Callback onStateChanged = nullptr;
};

// Фиксированный реестр без динамического выделения памяти.
constexpr size_t MAX_SUBSCRIBERS = 8;
bool subscribe(const Subscriber& subscriber);
State currentState();

void emitBoot();
void emitConnecting(const char* ssid, bool setupApActive = false);
void emitApStarted(const char* apSsid, const char* apPassword, const char* ip);
void emitConnected(const char* ssid, const char* ip);
void emitDisconnected(const char* ssid);

}  // namespace StartEvents
