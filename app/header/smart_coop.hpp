#pragma once

#include <chrono>
#include <future>
#include <memory>
#include <optional>

#include "i_database_handler.hpp"
#include "i_gpio_handler.hpp"

class SmartCoop {
 public:
  using Clock = std::chrono::steady_clock;

  SmartCoop(std::unique_ptr<IGpioHandler> gpio, std::unique_ptr<IDatabaseHandler> db,
            std::chrono::seconds uploadInterval);

  // One iteration of the loop; 'now' is passed in so the timing can be tested.
  void step(Clock::time_point now);

  void run();

 private:
  std::unique_ptr<IGpioHandler> gpio_;
  std::unique_ptr<IDatabaseHandler> db_;
  std::chrono::seconds uploadInterval_;
  bool ledOn_ = false;
  std::optional<Clock::time_point> lastHandOff_;
  std::future<void> upload_;  // last member: joined before db_ is destroyed
};
