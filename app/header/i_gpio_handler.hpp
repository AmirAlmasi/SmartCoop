#pragma once

class IGpioHandler {
 public:
  virtual ~IGpioHandler() = default;
  virtual void setLed(bool on) = 0;
};
