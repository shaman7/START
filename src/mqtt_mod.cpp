#include "mqtt_mod.h"

#include <PubSubClient.h>
#include <WiFi.h>
#include <esp_mac.h>

#include "config.h"
#include "logs.h"
#include "storage.h"

namespace {

struct Settings {
  bool enabled = false;
  String host;
  String user;
  String password;
  uint16_t port = MQTT_DEFAULT_PORT;
  String topicPrefix = "start";
};

Settings s;
WiFiClient s_net;
PubSubClient s_client(s_net);

bool s_clientConfigured = false;
uint32_t s_nextAttempt = 0;
uint32_t s_backoffMs = MQTT_RECONNECT_MS;
bool s_wasConnected = false;

// Состояние асинхронного теста (пишется из задачи, читается из loop/веб-сервера).
enum TestState : uint8_t { T_IDLE = 0, T_TESTING = 1, T_OK = 2, T_FAILED = 3 };
portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;
volatile uint8_t s_testState = T_IDLE;
char s_lastError[96] = "";

const char* testStateName(uint8_t st) {
  switch (st) {
    case T_TESTING: return "testing";
    case T_OK: return "ok";
    case T_FAILED: return "failed";
    default: return "idle";
  }
}

void loadSettings() {
  s.enabled = storage::getBool("mq_en", false);
  s.host = storage::getString("mq_host", "");
  s.port = (uint16_t)storage::getInt("mq_port", MQTT_DEFAULT_PORT);
  s.user = storage::getString("mq_user", "");
  s.password = storage::getString("mq_pass", "");
  s.topicPrefix = storage::getString("mq_prefix", "start");
}

void setLastError(const char* err) {
  snprintf(s_lastError, sizeof(s_lastError), "%s", err ? err : "");
}

void onMessage(char* topic, uint8_t* payload, unsigned int len) {
  char buf[65];
  unsigned int n = len < sizeof(buf) - 1 ? len : sizeof(buf) - 1;
  memcpy(buf, payload, n);
  buf[n] = 0;
  for (unsigned int i = 0; i < n; i++) {
    if (buf[i] < 32 || buf[i] > 126) buf[i] = '.';
  }
  logs::add("MQTT: принято [%s] %s", topic, buf);
}

void configureClient() {
  s_net.setTimeout(3000);  // таймаут connect() — чтобы loop() не зависал надолго
  s_client.setServer(s.host.c_str(), s.port);
  s_client.setCallback(onMessage);
  s_client.setSocketTimeout(3);
  s_client.setKeepAlive(15);
  s_clientConfigured = true;
}

void fillPublicJsonLocked(JsonObject o) {
  o["enabled"] = s.enabled;
  o["host"] = s.host;
  o["port"] = s.port;
  o["user"] = s.user;
  o["has_password"] = s.password.length() > 0;
  o["topic_prefix"] = s.topicPrefix;
  o["connected"] = s_client.connected();
  o["test_state"] = testStateName(s_testState);
  o["last_error"] = s_lastError;
}

bool validPrefix(const char* p) {
  size_t n = strlen(p);
  if (n == 0 || n > 64) return false;
  for (size_t i = 0; i < n; i++) {
    char c = p[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '-' || c == '/';
    if (!ok) return false;
  }
  return true;
}

// Разбирает и проверяет поля POST /api/mqtt в копию настроек n.
// Отсутствует поле или null — значение не меняется; password: "" — очистка.
bool buildSettings(JsonObjectConst in, Settings& n, String& err) {
  if (!in["enabled"].isNull()) {
    if (!in["enabled"].is<bool>()) {
      err = "enabled must be boolean";
      return false;
    }
    n.enabled = in["enabled"].as<bool>();
  }
  if (!in["host"].isNull()) {
    if (!in["host"].is<const char*>()) {
      err = "host must be string";
      return false;
    }
    n.host = in["host"].as<const char*>();
    n.host.trim();
    if (n.host.length() > 64) {
      err = "host too long";
      return false;
    }
    for (size_t i = 0; i < n.host.length(); i++) {
      char c = n.host[i];
      if (c <= ' ' || c == '/') {
        err = "host has invalid characters";
        return false;
      }
    }
  }
  if (!in["port"].isNull()) {
    if (!in["port"].is<int>()) {
      err = "port must be integer";
      return false;
    }
    int p = in["port"].as<int>();
    if (p < 1 || p > 65535) {
      err = "port out of range";
      return false;
    }
    n.port = (uint16_t)p;
  }
  if (!in["user"].isNull()) {
    if (!in["user"].is<const char*>()) {
      err = "user must be string";
      return false;
    }
    n.user = in["user"].as<const char*>();
    if (n.user.length() > 64) {
      err = "user too long";
      return false;
    }
  }
  if (!in["topic_prefix"].isNull()) {
    if (!in["topic_prefix"].is<const char*>()) {
      err = "topic_prefix must be string";
      return false;
    }
    n.topicPrefix = in["topic_prefix"].as<const char*>();
    if (!validPrefix(n.topicPrefix.c_str())) {
      err = "topic_prefix must be 1..64 chars [A-Za-z0-9_-/]";
      return false;
    }
  }
  if (!in["password"].isNull()) {
    if (!in["password"].is<const char*>()) {
      err = "password must be string or null";
      return false;
    }
    String pw = in["password"].as<const char*>();
    if (pw.length() > 128) {
      err = "password too long";
      return false;
    }
    n.password = pw;
  }
  if (n.enabled && n.host.length() == 0) {
    err = "host required when enabled";
    return false;
  }
  return true;
}

void testTask(void* arg) {
  char host[80];
  char user[40];
  char pass[70];
  uint16_t port;
  portENTER_CRITICAL(&s_mux);
  snprintf(host, sizeof(host), "%s", s.host.c_str());
  snprintf(user, sizeof(user), "%s", s.user.c_str());
  snprintf(pass, sizeof(pass), "%s", s.password.c_str());
  port = s.port;
  portEXIT_CRITICAL(&s_mux);

  char clientId[32];
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(clientId, sizeof(clientId), "start-test-%02X%02X", mac[4], mac[5]);

  WiFiClient net;
  net.setTimeout(4000);
  PubSubClient c(net);
  c.setServer(host, port);
  c.setSocketTimeout(4);

  bool ok = (strlen(user) == 0) ? c.connect(clientId) : c.connect(clientId, user, pass);
  int rc = c.state();
  if (ok) c.disconnect();
  net.stop();

  char err[64] = "";
  if (!ok) snprintf(err, sizeof(err), "connect failed, rc=%d", rc);
  logs::add(ok ? "MQTT: тест подключения к %s:%u — OK" : "MQTT: тест подключения к %s:%u — ошибка (%s)",
            host, (unsigned)port, err);

  portENTER_CRITICAL(&s_mux);
  if (ok) {
    setLastError("");
    s_testState = T_OK;
  } else {
    setLastError(err);
    s_testState = T_FAILED;
  }
  portEXIT_CRITICAL(&s_mux);

  vTaskDelete(NULL);
}

}  // namespace

namespace mqtt_mod {

void begin() {
  loadSettings();
  configureClient();
  s_nextAttempt = 0;
  s_backoffMs = MQTT_RECONNECT_MS;
}

bool enabled() { return s.enabled; }
bool connected() { return s_client.connected(); }

void fillPublicJson(JsonObject o) {
  portENTER_CRITICAL(&s_mux);
  fillPublicJsonLocked(o);
  portEXIT_CRITICAL(&s_mux);
}

bool validateJson(JsonObjectConst in, String& err) {
  Settings n = s;  // check only, no NVS write
  return buildSettings(in, n, err);
}

bool applyJson(JsonObjectConst in, String& err) {
  Settings n = s;  // validate on a copy, apply only as a whole
  if (!buildSettings(in, n, err)) return false;

  bool connChanged = n.enabled != s.enabled || n.host != s.host || n.port != s.port ||
                     n.user != s.user || n.password != s.password;
  s = n;
  storage::setBool("mq_en", s.enabled);
  storage::setString("mq_host", s.host);
  storage::setInt("mq_port", s.port);
  storage::setString("mq_user", s.user);
  if (s.password.length()) {
    storage::setString("mq_pass", s.password);
  } else {
    storage::remove("mq_pass");
  }
  storage::setString("mq_prefix", s.topicPrefix);

  if (connChanged) {
    if (s_client.connected()) s_client.disconnect();
    configureClient();
    s_nextAttempt = 0;
    s_backoffMs = MQTT_RECONNECT_MS;
    s_wasConnected = false;
    logs::add("MQTT: настройки обновлены (enabled=%d, %s:%u)", (int)s.enabled, s.host.c_str(),
              (unsigned)s.port);
  }
  return true;
}

bool startTest() {
  if (!s.host.length()) {
    portENTER_CRITICAL(&s_mux);
    setLastError("host is empty");
    s_testState = T_FAILED;
    portEXIT_CRITICAL(&s_mux);
    return true;  // результат сразу доступен в GET
  }
  portENTER_CRITICAL(&s_mux);
  if (s_testState == T_TESTING) {
    portEXIT_CRITICAL(&s_mux);
    return false;
  }
  s_testState = T_TESTING;
  setLastError("");
  portEXIT_CRITICAL(&s_mux);

  if (xTaskCreatePinnedToCore(testTask, "mqtt_test", 4096, nullptr, 1, nullptr, 0) != pdPASS) {
    portENTER_CRITICAL(&s_mux);
    setLastError("out of memory");
    s_testState = T_FAILED;
    portEXIT_CRITICAL(&s_mux);
    logs::add("MQTT: не удалось запустить задачу теста");
  }
  return true;
}

void loop() {
  if (!s_clientConfigured) return;

  if (s_client.connected()) {
    s_wasConnected = true;
    s_backoffMs = MQTT_RECONNECT_MS;
    s_client.loop();
    return;
  }

  if (s_wasConnected) {
    s_wasConnected = false;
    logs::add("MQTT: соединение потеряно");
  }

  if (!s.enabled || s.host.length() == 0 || WiFi.status() != WL_CONNECTED) return;
  if (s_testState == T_TESTING) return;  // не мешаем тесту (он на отдельном клиенте)
  if ((int32_t)(millis() - s_nextAttempt) < 0) return;

  char clientId[32];
  uint8_t mac[6] = {0};
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  snprintf(clientId, sizeof(clientId), "start-%02X%02X", mac[4], mac[5]);

  bool ok = s.user.length() == 0 ? s_client.connect(clientId)
                                 : s_client.connect(clientId, s.user.c_str(), s.password.c_str());
  if (ok) {
    String sub = s.topicPrefix + "/cmd";
    s_client.subscribe(sub.c_str());
    portENTER_CRITICAL(&s_mux);
    setLastError("");
    portEXIT_CRITICAL(&s_mux);
    logs::add("MQTT: подключено к %s:%u", s.host.c_str(), (unsigned)s.port);
  } else {
    char err[48];
    snprintf(err, sizeof(err), "connect failed, rc=%d", s_client.state());
    portENTER_CRITICAL(&s_mux);
    setLastError(err);
    portEXIT_CRITICAL(&s_mux);
    // экспоненциальный backoff 5 → 10 → 20 → 40 → 60 с
    s_backoffMs = s_backoffMs >= MQTT_RECONNECT_MS * 12 ? MQTT_RECONNECT_MS * 12 : s_backoffMs * 2;
    if (s_backoffMs > 60000) s_backoffMs = 60000;
    s_nextAttempt = millis() + s_backoffMs;
  }
}

}  // namespace mqtt_mod
