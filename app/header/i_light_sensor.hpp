#pragma once

#include <optional>

class ILightSensor {
 public:
  virtual ~ILightSensor() = default;
  // Illuminance in lux, or nothing if the sensor could not be read.
  virtual std::optional<double> readLux() = 0;
};
