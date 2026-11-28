#include "../ClockWeatherCYD/mqtt_display.h"
#include <assert.h>
#include <math.h>
#include <string.h>

int main() {
  char out[8];
  const uint8_t message[] = {'2','4','.','5',',','6','1'};
  size_t copied = copyMqttPayload(message, sizeof(message), out, sizeof(out));
  assert(copied == 7);
  assert(strcmp(out, "24.5,61") == 0);

  const uint8_t longer[] = {'1','2','3','4','5','6','7','8','9'};
  copied = copyMqttPayload(longer, sizeof(longer), out, sizeof(out));
  assert(copied == sizeof(out) - 1);
  assert(strcmp(out, "1234567") == 0);

  float value = NAN;
  assert(parseMqttFloat(" 24.5\r\n", value));
  assert(value > 24.49f && value < 24.51f);
  assert(!parseMqttFloat("not-a-number", value));
  assert(!parseMqttFloat("42junk", value));

  out[0] = 'x';
  copied = copyMqttPayload(nullptr, 10, out, sizeof(out));
  assert(copied == 0);
  assert(out[0] == '\0');
}
