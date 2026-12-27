// storage.h — тонкая обёртка над Preferences (NVS) с версией схемы.
// ВАЖНО: имена ключей NVS не длиннее 15 символов.
#pragma once
#include <Arduino.h>

namespace storage {

void begin();
bool ready();

// Версия схемы настроек (ключ cfg_ver).
uint16_t schemaVersion();
void setSchemaVersion(uint16_t v);

String getString(const char* key, const String& def = String());
bool setString(const char* key, const String& value);

int32_t getInt(const char* key, int32_t def = 0);
bool setInt(const char* key, int32_t value);

bool getBool(const char* key, bool def = false);
bool setBool(const char* key, bool value);

bool hasKey(const char* key);
void remove(const char* key);

// Полная очистка пространства имён (factory reset).
bool clearAll();

// Boot Guard: число стартов без стабильной работы.
uint32_t getBootFailures();
void setBootFailures(uint32_t v);

}  // namespace storage
