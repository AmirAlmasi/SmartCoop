#pragma once

#include <optional>

#include "i_light_sensor.hpp"

// BH1750 light sensor on I2C (default bus 1, address 0x23). Needs the hardware, so it is
// only used through the factory.
class Bh1750Sensor : public ILightSensor {
 public:
  explicit Bh1750Sensor(int bus = 1, int address = 0x23);
  ~Bh1750Sensor() override;

  Bh1750Sensor(const Bh1750Sensor&) = delete;
  Bh1750Sensor& operator=(const Bh1750Sensor&) = delete;

  std::optional<double> readLux() override;

 private:
  int fd_;
};
