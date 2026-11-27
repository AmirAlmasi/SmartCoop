#pragma once

#include <chrono>
#include <optional>

#include "actuator.hpp"

class IClimateController {
 public:
  using Clock = std::chrono::steady_clock;

  virtual ~IClimateController() = default;

  // Reads the temperature and switches the heater/fan as needed. Returns the temperature
  // in degrees Celsius, or nothing if the sensor could not be read.
  virtual std::optional<double> step(Clock::time_point now) = 0;
  virtual void evaluate(const std::optional<double>& temperature, Clock::time_point now) = 0;

  // Whether the device is currently switched on (always false for Actuator::Light).
  virtual bool isOn(Actuator actuator) const = 0;

  // Manual control. ON keeps the device running until an OFF command (automatic control
  // leaves it alone); the other device is switched off first. OFF stops the device and
  // hands it back to automatic control.
  virtual void command(Actuator actuator, bool on, Clock::time_point now, Clock::duration manualDuration = Clock::duration::zero()) = 0;

  // Explicitly switches the heater and the fan off (always writes the off level to both).
  virtual void setLimits(double minC, double maxC, Clock::duration runTime) = 0;
  virtual void shutdown() = 0;
};
