#include "bh1750_sensor.hpp"

#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cstdint>
#include <stdexcept>
#include <string>
#include <thread>

namespace {
constexpr std::uint8_t POWER_ON = 0x01;
constexpr std::uint8_t CONTINUOUS_HIGH_RES = 0x10;
constexpr double COUNTS_PER_LUX = 1.2;
}  // namespace

Bh1750Sensor::Bh1750Sensor(int bus, int address)
    : fd_(::open(("/dev/i2c-" + std::to_string(bus)).c_str(), O_RDWR)) {
  if (fd_ < 0) throw std::runtime_error("Cannot open /dev/i2c-" + std::to_string(bus));
  const std::uint8_t on[] = {POWER_ON};
  const std::uint8_t mode[] = {CONTINUOUS_HIGH_RES};
  if (ioctl(fd_, I2C_SLAVE, address) < 0 || ::write(fd_, on, 1) != 1 ||
      ::write(fd_, mode, 1) != 1) {
    ::close(fd_);
    throw std::runtime_error("BH1750 not responding at address " + std::to_string(address));
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(200));  // first conversion
}

Bh1750Sensor::~Bh1750Sensor() { ::close(fd_); }

std::optional<double> Bh1750Sensor::readLux() {
  std::uint8_t data[2];
  if (::read(fd_, data, 2) != 2) return std::nullopt;
  return ((data[0] << 8) | data[1]) / COUNTS_PER_LUX;
}
