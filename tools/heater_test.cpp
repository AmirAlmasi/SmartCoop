// Standalone heater relay check. Run: ./tools/heater_test [seconds_on]   (default 3, max 30)
#include <lgpio.h>
#include <stdio.h>
#include <stdlib.h>

constexpr int RELAY_PIN = 23;       // BCM23 -> relay IN2
constexpr bool ACTIVE_HIGH = true;       // false if the relay jumper is set to Low trigger

int main(int argc, char** argv) {
  double seconds = argc > 1 ? atof(argv[1]) : 3.0;
  if (seconds <= 0 || seconds > 30) seconds = 3.0;

  int h = lgGpiochipOpen(0);
  if (h < 0) {
    printf("Cannot open gpiochip0: %s\n", lguErrorText(h));
    return 1;
  }
  int rc = lgGpioClaimOutput(h, 0, RELAY_PIN, ACTIVE_HIGH ? 0 : 1);  // start OFF
  if (rc < 0) {
    printf("Cannot claim GPIO%d: %s (is another program using it?)\n", RELAY_PIN, lguErrorText(rc));
    lgGpiochipClose(h);
    return 1;
  }

  printf("heater ON for %.1f s (GPIO%d)\n", seconds, RELAY_PIN);
  lgGpioWrite(h, RELAY_PIN, ACTIVE_HIGH ? 1 : 0);
  lguSleep(seconds);
  lgGpioWrite(h, RELAY_PIN, ACTIVE_HIGH ? 0 : 1);
  printf("heater OFF\n");
  lgGpiochipClose(h);
}
