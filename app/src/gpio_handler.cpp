#include "gpio_handler.hpp"

#include <stdexcept>
#include <string>
#include <utility>

GpioHandler::GpioHandler(std::unique_ptr<ILgpio> lgpio, int ledPin)
    : lgpio_(std::move(lgpio)), chip_(lgpio_->gpiochipOpen(0)), ledPin_(ledPin) {
  if (chip_ < 0) {
    throw std::runtime_error(std::string("Cannot open gpiochip0: ") + lgpio_->errorText(chip_));
  }
  int rc = lgpio_->gpioClaimOutput(chip_, 0, ledPin_, 0);
  if (rc < 0) {
    lgpio_->gpiochipClose(chip_);
    throw std::runtime_error("Cannot claim GPIO" + std::to_string(ledPin_) + ": " +
                             lgpio_->errorText(rc));
  }
}

GpioHandler::~GpioHandler() {
  lgpio_->gpioWrite(chip_, ledPin_, 0);
  lgpio_->gpiochipClose(chip_);
}

void GpioHandler::setLed(bool on) { lgpio_->gpioWrite(chip_, ledPin_, on ? 1 : 0); }
