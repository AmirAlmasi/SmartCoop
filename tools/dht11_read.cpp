// Standalone DHT11 check. Build with the project: cd build && cmake .. && make; run: ./tools/dht11_read
#include <lgpio.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

constexpr int DHT_PIN = 4;  // BCM4 (GPIO4 on the extension board)

static long nowUs() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000000L + t.tv_nsec / 1000;
}

// Busy-waits while the pin equals 'level'; returns how long it stayed (us), -1 on timeout.
static long waitWhile(int h, int level) {
  long start = nowUs();
  while (lgGpioRead(h, DHT_PIN) == level)
    if (nowUs() - start > 200) return -1;
  return nowUs() - start;
}

// Returns 0 on success, negative on error.
static int readDht11(int h, double& humidity, double& temperature) {
  lgGpioClaimOutput(h, 0, DHT_PIN, 0);  // start signal: pull low for 18 ms
  lguSleep(0.018);
  lgGpioClaimInput(h, LG_SET_PULL_UP, DHT_PIN);  // release the line, sensor answers

  if (waitWhile(h, 1) < 0 || waitWhile(h, 0) < 0 || waitWhile(h, 1) < 0) return -1;  // handshake

  uint8_t data[5] = {0};
  for (int i = 0; i < 40; ++i) {
    if (waitWhile(h, 0) < 0) return -2;  // ~50 us low
    long high = waitWhile(h, 1);         // ~27 us = 0, ~70 us = 1
    if (high < 0) return -2;
    data[i / 8] = (data[i / 8] << 1) | (high > 40);
  }

  if (((data[0] + data[1] + data[2] + data[3]) & 0xFF) != data[4]) return -3;
  humidity = data[0] + data[1] / 10.0;
  temperature = data[2] + data[3] / 10.0;
  return 0;
}

int main() {
  int h = lgGpiochipOpen(0);
  if (h < 0) {
    printf("Cannot open gpiochip0: %s\n", lguErrorText(h));
    return 1;
  }

  for (int attempt = 1; attempt <= 10; ++attempt) {
    double humidity = 0, temperature = 0;
    int rc = readDht11(h, humidity, temperature);
    if (rc == 0)
      printf("#%d OK    humidity %.1f %%   temperature %.1f C\n", attempt, humidity, temperature);
    else
      printf("#%d FAIL  %s\n", attempt, rc == -3 ? "checksum" : "timeout (no/garbled response)");
    lguSleep(2.0);  // DHT11 needs >= 1 s between reads
  }
  lgGpiochipClose(h);
}
