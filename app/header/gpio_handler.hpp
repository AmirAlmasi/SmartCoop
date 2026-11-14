#pragma once

#include <memory>

#include "i_gpio_handler.hpp"
#include "i_lgpio.hpp"

class GpioHandler : public IGpioHandler {
 public:
  GpioHandler(std::unique_ptr<ILgpio> lgpio, int ledPin);
  ~GpioHandler() override;

  GpioHandler(const GpioHandler&) = delete;
  GpioHandler& operator=(const GpioHandler&) = delete;

  void setLed(bool on) override;

 private:
  std::unique_ptr<ILgpio> lgpio_;
  int chip_;
  int ledPin_;
};
