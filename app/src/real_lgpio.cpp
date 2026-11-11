#include "real_lgpio.hpp"

#include <lgpio.h>

int RealLgpio::gpiochipOpen(int gpioDev) { return lgGpiochipOpen(gpioDev); }
int RealLgpio::gpiochipClose(int handle) { return lgGpiochipClose(handle); }
int RealLgpio::gpioClaimOutput(int handle, int lFlags, int gpio, int level) {
  return lgGpioClaimOutput(handle, lFlags, gpio, level);
}
int RealLgpio::gpioWrite(int handle, int gpio, int level) {
  return lgGpioWrite(handle, gpio, level);
}
const char* RealLgpio::errorText(int error) { return lguErrorText(error); }
