#include "relay.hpp"

#include <stdexcept>
#include <string>
#include <utility>

Relay::Relay(std::unique_ptr<ILgpio> lgpio, int pin, bool activeHigh)
    : lgpio_(std::move(lgpio)), chip_(lgpio_->gpiochipOpen(0)), pin_(pin), activeHigh_(activeHigh) {
  if (chip_ < 0) {
    throw std::runtime_error(std::string("Cannot open gpiochip0: ") + lgpio_->errorText(chip_));
  }
  int rc = lgpio_->gpioClaimOutput(chip_, 0, pin_, level(false));
  if (rc < 0) {
    lgpio_->gpiochipClose(chip_);
    throw std::runtime_error("Cannot claim GPIO" + std::to_string(pin_) + ": " +
                             lgpio_->errorText(rc));
  }
}

Relay::~Relay() {
  lgpio_->gpioWrite(chip_, pin_, level(false));
  lgpio_->gpiochipClose(chip_);
}

void Relay::setOn(bool on) { lgpio_->gpioWrite(chip_, pin_, level(on)); }
