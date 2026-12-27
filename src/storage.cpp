#include "storage.h"

#include <Preferences.h>

#include "config.h"

namespace storage {

static Preferences s_prefs;
static bool s_ready = false;
static const char* NS = "start";

void begin() {
  s_ready = s_prefs.begin(NS, false);
}

bool ready() { return s_ready; }

uint16_t schemaVersion() {
  if (!s_ready) return 0;
  return s_prefs.getUShort("cfg_ver", 0);
}

void setSchemaVersion(uint16_t v) {
  if (!s_ready) return;
  s_prefs.putUShort("cfg_ver", v);
}

String getString(const char* key, const String& def) {
  if (!s_ready) return def;
  // Ядро ESP32 логирует E-строку на каждый отсутствующий ключ; пустой NVS — норма, поэтому спрашиваем isKey.
  if (!s_prefs.isKey(key)) return def;
  return s_prefs.getString(key, def);
}

bool setString(const char* key, const String& value) {
  if (!s_ready) return false;
  return s_prefs.putString(key, value) > 0;
}

int32_t getInt(const char* key, int32_t def) {
  if (!s_ready) return def;
  return s_prefs.getInt(key, def);
}

bool setInt(const char* key, int32_t value) {
  if (!s_ready) return false;
  return s_prefs.putInt(key, value) == sizeof(int32_t);
}

bool getBool(const char* key, bool def) {
  if (!s_ready) return def;
  return s_prefs.getBool(key, def);
}

bool setBool(const char* key, bool value) {
  if (!s_ready) return false;
  return s_prefs.putBool(key, value) == 1;
}

bool hasKey(const char* key) {
  if (!s_ready) return false;
  return s_prefs.isKey(key);
}

void remove(const char* key) {
  if (!s_ready) return;
  s_prefs.remove(key);
}

bool clearAll() {
  if (!s_ready) return false;
  return s_prefs.clear() != 0;
}

uint32_t getBootFailures() {
  if (!s_ready) return 0;
  return s_prefs.getUInt("boot_fail", 0);
}

void setBootFailures(uint32_t v) {
  if (!s_ready) return;
  s_prefs.putUInt("boot_fail", v);
}

}  // namespace storage
