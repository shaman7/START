// mqtt_mod.h — MQTT-клиент (PubSubClient): неблокирующий реконнект и асинхронный тест.
// Пароль никогда не отдаётся наружу: только флаг has_password.
#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace mqtt_mod {

void begin();
void loop();

bool enabled();
bool connected();

// Заполняет JSON для GET /api/mqtt по контракту (без пароля).
void fillPublicJson(JsonObject o);

// Применяет POST /api/mqtt. Отсутствующий/null password сохраняет старый, "" очищает.
// При ошибке возвращает false и пишет текст в err; частичных изменений не бывает.
bool applyJson(JsonObjectConst in, String& err);

// Только проверка полей (без записи в NVS) — для атомарного импорта config.json.
bool validateJson(JsonObjectConst in, String& err);

// Асинхронный тест подключения (отдельная задача FreeRTOS). false — тест уже идёт.
bool startTest();

}  // namespace mqtt_mod
