// logs.h — кольцевой буфер последних строк в RAM (без записи во flash).
#pragma once
#include <Arduino.h>

namespace logs {

// Добавить строку (printf-формат). Таймстамп подставляется автоматически.
void add(const char* fmt, ...);

size_t count();
// Вернуть строку по индексу: 0 — самая старая из сохранённых, count()-1 — последняя.
String line(size_t index);

}  // namespace logs
