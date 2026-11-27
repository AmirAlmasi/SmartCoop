#pragma once

// A switched load (fan, heater, ...).
class IRelay {
 public:
  virtual ~IRelay() = default;
  virtual void setOn(bool on) = 0;
};
