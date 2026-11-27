#pragma once

#include "i_lgpio.hpp"

class RealLgpio : public ILgpio {
 public:
  int gpiochipOpen(int gpioDev) override;
  int gpiochipClose(int handle) override;
  int gpioClaimOutput(int handle, int lFlags, int gpio, int level) override;
  int gpioWrite(int handle, int gpio, int level) override;
  const char* errorText(int error) override;
};
