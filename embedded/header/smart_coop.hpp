#pragma once

#include <atomic>
#include <chrono>
#include <future>
#include <memory>
#include <optional>

#include "i_climate_controller.hpp"
#include "coop_config.hpp"
#include "i_database_handler.hpp"
#include "i_gpio_handler.hpp"
#include "i_light_sensor.hpp"
#include "i_mqtt_gateway.hpp"
#include "i_system_metrics.hpp"

class SmartCoop {
 public:
  using Clock = std::chrono::steady_clock;

  struct Intervals {
    std::chrono::seconds light;    // light sensor reads
    std::chrono::seconds metrics;  // system metrics snapshots
    std::chrono::seconds upload;   // database hand-offs
  };

  SmartCoop(std::unique_ptr<IGpioHandler> gpio, std::unique_ptr<IDatabaseHandler> db,
            std::unique_ptr<IClimateController> climate, std::unique_ptr<ILightSensor> light,
            std::unique_ptr<IMqttGateway> mqtt, std::unique_ptr<ISystemMetrics> metrics,
            Intervals intervals, CoopConfig config = {});

  // One iteration of the loop; 'now' is passed in so the timing can be tested.
  void step(Clock::time_point now);

  // Loops until 'keepRunning' becomes false (set from a signal handler), so that the
  // destructors can switch the LED, heater and fan off.
  void run(const std::atomic<bool>& keepRunning);

 private:
  void apply(const ActuatorCommand& command, Clock::time_point now);
  // Buffers the state of a device every step.
  void recordActuator(const std::string& name, bool on, bool& previous);
  // Buffers a "<name>_switched" row for every device that changed since the last check.
  void recordSwitches();
  // Uploads what is still buffered and waits for it, so nothing is lost on exit.
  void flushDatabase() noexcept;
  void recordTemperature(const std::optional<double>& temperature);
  void readLight();
  void recordMetrics();
  void handOffWhenDue(Clock::time_point now);

  // Explicitly switches the LED, heater and fan off; called when run() ends.
  void shutdown() noexcept;

  std::unique_ptr<IGpioHandler> gpio_;
  std::unique_ptr<IDatabaseHandler> db_;
  std::unique_ptr<IClimateController> climate_;
  std::unique_ptr<ILightSensor> light_;
  std::unique_ptr<IMqttGateway> mqtt_;
  std::unique_ptr<ISystemMetrics> metrics_;
  Intervals intervals_;
  CoopConfig config_;
  std::optional<Clock::time_point> heaterManualUntil_, fanManualUntil_, ledManualUntil_;
  std::optional<Clock::time_point> lastTemperatureRead_;
  std::optional<double> cachedTemperature_;
  std::optional<Clock::time_point> lastLightRead_;
  std::optional<Clock::time_point> lastMetrics_;
  bool ledOn_ = false;
  bool heaterWasOn_ = false;
  bool fanWasOn_ = false;
  bool ledWasOn_ = false;
  std::optional<Clock::time_point> lastHandOff_;
  std::future<void> upload_;  // last member: joined before db_ is destroyed
};
