#include "smart_coop.hpp"

#include <cmath>
#include <iostream>
#include <thread>
#include <utility>

namespace {
constexpr std::chrono::seconds LOOP_PERIOD{1};
}

SmartCoop::SmartCoop(std::unique_ptr<IGpioHandler> gpio, std::unique_ptr<IDatabaseHandler> db,
                     std::unique_ptr<IClimateController> climate,
                     std::chrono::seconds uploadInterval)
    : gpio_(std::move(gpio)),
      db_(std::move(db)),
      climate_(std::move(climate)),
      uploadInterval_(uploadInterval) {}

void SmartCoop::step(Clock::time_point now) {
  if (!lastHandOff_) lastHandOff_ = now;

  ledOn_ = !ledOn_;
  gpio_->setLed(ledOn_);
  db_->setValue("led", ledOn_ ? 1 : 0);
  std::cout << "LED " << (ledOn_ ? "ON" : "OFF") << std::endl;

  if (const auto temperature = climate_->step(now)) {
    db_->setValue("temperature_x10", static_cast<int>(std::lround(*temperature * 10)));
    std::cout << "Temperature " << *temperature << " C" << std::endl;
  }

  if (upload_.valid() && upload_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    try {
      upload_.get();
    } catch (const std::exception& e) {
      std::cerr << "Database upload failed: " << e.what() << std::endl;
    }
  }
  if (!upload_.valid() && now - *lastHandOff_ >= uploadInterval_) {
    upload_ = db_->handOff();
    lastHandOff_ = now;
  }
}

void SmartCoop::run(const std::atomic<bool>& keepRunning) {
  while (keepRunning) {
    step(Clock::now());
    std::this_thread::sleep_for(LOOP_PERIOD);
  }
}
