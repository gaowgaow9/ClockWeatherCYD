#pragma once
#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

inline size_t copyMqttPayload(const uint8_t *payload, size_t length, char *output, size_t outputSize) {
  if (outputSize == 0 || output == nullptr) return 0;
  if (payload == nullptr) length = 0;
  const size_t copied = length < outputSize - 1 ? length : outputSize - 1;
  if (copied != 0) memcpy(output, payload, copied);
  output[copied] = '\0';
  return copied;
}

inline bool parseMqttFloat(const char *text, float &value) {
  if (text == nullptr) return false;
  char *end = nullptr;
  float parsed = strtof(text, &end);
  if (end == text || !isfinite(parsed)) return false;
  while (*end && isspace(static_cast<unsigned char>(*end))) ++end;
  if (*end != '\0') return false;
  value = parsed;
  return true;
}
