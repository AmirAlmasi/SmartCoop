#pragma once

// The subset of the lgpio C library used by the application.
class ILgpio {
 public:
  virtual ~ILgpio() = default;
  virtual int gpiochipOpen(int gpioDev) = 0;
  virtual int gpiochipClose(int handle) = 0;
  virtual int gpioClaimOutput(int handle, int lFlags, int gpio, int level) = 0;
  virtual int gpioWrite(int handle, int gpio, int level) = 0;
  virtual const char* errorText(int error) = 0;
};
