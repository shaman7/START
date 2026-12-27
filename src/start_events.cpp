#include "start_events.h"

namespace StartEvents {
namespace {
Subscriber subscribers[MAX_SUBSCRIBERS];
size_t subscriberCount = 0;
State state = State::UNKNOWN;

void notifyState(State next, const Event& event) {
  if (state == next) return;
  state = next;
  Event stateEvent = event;
  stateEvent.state = next;
  for (size_t i = 0; i < subscriberCount; ++i) {
    if (subscribers[i].onStateChanged) {
      subscribers[i].onStateChanged(subscribers[i].context, stateEvent);
    }
  }
}

void dispatch(Callback Subscriber::*member, const Event& event) {
  for (size_t i = 0; i < subscriberCount; ++i) {
    Callback callback = subscribers[i].*member;
    if (callback) callback(subscribers[i].context, event);
  }
}
}  // namespace

bool subscribe(const Subscriber& subscriber) {
  if (subscriberCount >= MAX_SUBSCRIBERS) return false;
  // Один context регистрируется только один раз.
  for (size_t i = 0; i < subscriberCount; ++i) {
    if (subscribers[i].context == subscriber.context) return false;
  }
  subscribers[subscriberCount++] = subscriber;
  return true;
}

State currentState() { return state; }

void emitBoot() {
  Event event{State::BOOT, nullptr, nullptr, nullptr};
  notifyState(State::BOOT, event);
  dispatch(&Subscriber::onBoot, event);
}

void emitConnecting(const char* ssid, bool setupApActive) {
  const State next = setupApActive ? State::AP_STA_CONNECTING : State::CONNECTING;
  Event event{next, ssid, nullptr, nullptr};
  notifyState(next, event);
  dispatch(&Subscriber::onConnecting, event);
}

void emitApStarted(const char* apSsid, const char* apPassword, const char* ip) {
  Event event{State::AP_MODE, apSsid, apPassword, ip};
  notifyState(State::AP_MODE, event);
  dispatch(&Subscriber::onApStarted, event);
}

void emitConnected(const char* ssid, const char* ip) {
  Event event{State::CONNECTED, ssid, nullptr, ip};
  notifyState(State::CONNECTED, event);
  dispatch(&Subscriber::onConnected, event);
}

void emitDisconnected(const char* ssid) {
  Event event{State::DISCONNECTED, ssid, nullptr, nullptr};
  notifyState(State::DISCONNECTED, event);
  dispatch(&Subscriber::onDisconnected, event);
}

}  // namespace StartEvents
