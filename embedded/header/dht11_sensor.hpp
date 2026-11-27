#pragma once

#include <chrono>
#include <optional>

#include "i_temperature_sensor.hpp"

// DHT11 on one GPIO pin, read with lgpio. Needs the hardware, so it is only used through
// the factory. The protocol is timed in software and the sensor fails when read faster than every 2 s, so
// the hardware is read at most every 2 s and the last good value is returned in between.
class Dht11Sensor : public ITemperatureSensor {
 public:
  explicit Dht11Sensor(int pin);
  ~Dht11Sensor() override;

  Dht11Sensor(const Dht11Sensor&) = delete;
  Dht11Sensor& operator=(const Dht11Sensor&) = delete;

  std::optional<double> readCelsius() override;

 private:
  bool readOnce(double& temperature);

  using Clock = std::chrono::steady_clock;
  std::optional<Clock::time_point> lastAttempt_;
  std::optional<double> lastGood_;
  Clock::time_point lastGoodAt_{};

  int chip_;
  int pin_;
};
