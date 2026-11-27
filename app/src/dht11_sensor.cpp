#include "dht11_sensor.hpp"

#include <lgpio.h>

#include <cstdint>
#include <chrono>
#include <ctime>
#include <stdexcept>
#include <string>

namespace {
constexpr std::chrono::seconds MIN_READ_INTERVAL{2};  // the DHT11 fails when read faster
constexpr std::chrono::seconds MAX_AGE{10};           // a cached reading is used for this long
constexpr long PULSE_TIMEOUT_US = 200;

long nowUs() {
  timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec * 1000000L + t.tv_nsec / 1000;
}
}  // namespace

Dht11Sensor::Dht11Sensor(int pin) : chip_(lgGpiochipOpen(0)), pin_(pin) {
  if (chip_ < 0) {
    throw std::runtime_error(std::string("Cannot open gpiochip0: ") + lguErrorText(chip_));
  }
}

Dht11Sensor::~Dht11Sensor() { lgGpiochipClose(chip_); }

std::optional<double> Dht11Sensor::readCelsius() {
  const auto now = std::chrono::steady_clock::now();
  if (!lastAttempt_ || now - *lastAttempt_ >= MIN_READ_INTERVAL) {
    lastAttempt_ = now;
    double temperature = 0;
    if (readOnce(temperature)) {
      lastGood_ = temperature;
      lastGoodAt_ = now;
    }
  }
  if (lastGood_ && now - lastGoodAt_ <= MAX_AGE) return lastGood_;
  return std::nullopt;
}

bool Dht11Sensor::readOnce(double& temperature) {
  // Busy-waits while the pin equals 'level'; returns how long it stayed (us), -1 on timeout.
  auto waitWhile = [this](int level) -> long {
    const long start = nowUs();
    while (lgGpioRead(chip_, pin_) == level)
      if (nowUs() - start > PULSE_TIMEOUT_US) return -1;
    return nowUs() - start;
  };

  lgGpioClaimOutput(chip_, 0, pin_, 0);  // start signal: pull low for 18 ms
  lguSleep(0.018);
  lgGpioClaimInput(chip_, LG_SET_PULL_UP, pin_);  // release the line, the sensor answers

  if (waitWhile(1) < 0 || waitWhile(0) < 0 || waitWhile(1) < 0) return false;

  std::uint8_t data[5] = {0};
  for (int i = 0; i < 40; ++i) {
    if (waitWhile(0) < 0) return false;
    const long high = waitWhile(1);  // ~27 us = 0, ~70 us = 1
    if (high < 0) return false;
    data[i / 8] = static_cast<std::uint8_t>((data[i / 8] << 1) | (high > 40));
  }

  if (((data[0] + data[1] + data[2] + data[3]) & 0xFF) != data[4]) return false;
  temperature = data[2] + data[3] / 10.0;
  return true;
}
