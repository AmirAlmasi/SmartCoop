#pragma once

#include <memory>

#include "i_lgpio.hpp"
#include "i_relay.hpp"

// A relay module input on one GPIO pin. Starts switched off and is switched off again on
// destruction.
class Relay : public IRelay {
 public:
  Relay(std::unique_ptr<ILgpio> lgpio, int pin, bool activeHigh = true);
  ~Relay() override;

  Relay(const Relay&) = delete;
  Relay& operator=(const Relay&) = delete;

  void setOn(bool on) override;

 private:
  int level(bool on) const { return (on == activeHigh_) ? 1 : 0; }

  std::unique_ptr<ILgpio> lgpio_;
  int chip_;
  int pin_;
  bool activeHigh_;
};
