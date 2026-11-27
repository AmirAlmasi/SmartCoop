#pragma once

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <optional>

#include "i_climate_controller.hpp"
#include "i_database_handler.hpp"
#include "i_gpio_handler.hpp"
#include "i_light_sensor.hpp"
#include "i_mqtt_gateway.hpp"

class SmartCoop {
 public:
  using Clock = std::chrono::steady_clock;

  SmartCoop(std::unique_ptr<IGpioHandler> gpio, std::unique_ptr<IDatabaseHandler> db,
            std::unique_ptr<IClimateController> climate, std::unique_ptr<ILightSensor> light,
            std::unique_ptr<IMqttGateway> mqtt, std::chrono::seconds lightInterval,
            std::chrono::seconds uploadInterval);

  // One iteration of the loop; 'now' is passed in so the timing can be tested.
  void step(Clock::time_point now);

  // Loops until 'keepRunning' becomes false (set from a signal handler), so that the
  // destructors can switch the LED, heater and fan off.
  void run(const std::atomic<bool>& keepRunning);

 private:
  void apply(const ActuatorCommand& command, Clock::time_point now);

  // Explicitly switches the LED, heater and fan off; called when run() ends.
  void shutdown() noexcept;

  std::unique_ptr<IGpioHandler> gpio_;
  std::unique_ptr<IDatabaseHandler> db_;
  std::unique_ptr<IClimateController> climate_;
  std::unique_ptr<ILightSensor> light_;
  std::unique_ptr<IMqttGateway> mqtt_;
  std::chrono::seconds lightInterval_;
  std::optional<Clock::time_point> lastLightRead_;
  std::chrono::seconds uploadInterval_;
  bool ledOn_ = false;
  std::optional<Clock::time_point> lastHandOff_;
  std::future<void> upload_;  // last member: joined before db_ is destroyed
};
