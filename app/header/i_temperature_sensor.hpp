#pragma once

#include <optional>

class ITemperatureSensor {
 public:
  virtual ~ITemperatureSensor() = default;
  // Temperature in degrees Celsius, or nothing if the sensor could not be read.
  virtual std::optional<double> readCelsius() = 0;
};
