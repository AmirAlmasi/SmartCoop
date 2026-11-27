#include "smart_coop.hpp"
#include "systemd_watchdog.hpp"
#include <cstdlib>

#include <iostream>
#include <thread>
#include <utility>

namespace {
constexpr std::chrono::seconds LOOP_PERIOD{1};
constexpr std::chrono::milliseconds STOP_POLL{50};

}

SmartCoop::SmartCoop(std::unique_ptr<IGpioHandler> gpio, std::unique_ptr<IDatabaseHandler> db,
                     std::unique_ptr<IClimateController> climate, std::unique_ptr<ILightSensor> light,
                     std::unique_ptr<IMqttGateway> mqtt, std::unique_ptr<ISystemMetrics> metrics,
                     Intervals intervals, CoopConfig config)
    : gpio_(std::move(gpio)),
      db_(std::move(db)),
      climate_(std::move(climate)),
      light_(std::move(light)),
      mqtt_(std::move(mqtt)),
      metrics_(std::move(metrics)),
      intervals_(intervals), config_(config) {}

void SmartCoop::step(Clock::time_point now) {
  if (!lastHandOff_) lastHandOff_ = now;

  auto commands = mqtt_->step(now);
  if (auto update = mqtt_->takeConfigUpdate()) {
    config_ = *update;
    intervals_ = {config_.lightInterval, config_.metricsInterval, config_.uploadInterval};
    climate_->setLimits(config_.temperatureMinC, config_.temperatureMaxC, config_.climateRunTime);
    mqtt_->publishConfig(config_);
  }

  for (auto command : commands) { if (command.on && command.duration.count() == 0) command.duration = config_.manualOverride;
    if (!command.on) command.duration = std::chrono::seconds::zero(); apply(command, now); }
  recordSwitches();

  if (!lastTemperatureRead_ || now - *lastTemperatureRead_ >= config_.temperatureInterval) {
    lastTemperatureRead_ = now;
    cachedTemperature_ = climate_->step(now);
    recordTemperature(cachedTemperature_);
  } else {
    climate_->evaluate(cachedTemperature_, now);
  }
  recordSwitches();

  const bool heaterOn = climate_->isOn(Actuator::Heater);
  const bool fanOn = climate_->isOn(Actuator::Fan);
  db_->setValue("heater_on", heaterOn ? 1 : 0);
  db_->setValue("fan_on", fanOn ? 1 : 0);
  db_->setValue("led_on", ledOn_ ? 1 : 0);
  mqtt_->publishActuatorState(Actuator::Heater, heaterOn);
  mqtt_->publishActuatorState(Actuator::Fan, fanOn);
  mqtt_->publishActuatorState(Actuator::Light, ledOn_);

  if (!lastLightRead_ || now - *lastLightRead_ >= intervals_.light) {
    lastLightRead_ = now;
    readLight();
  }
  if (!lastMetrics_ || now - *lastMetrics_ >= intervals_.metrics) {
    lastMetrics_ = now;
    recordMetrics();
  }
  handOffWhenDue(now);
}

void SmartCoop::apply(const ActuatorCommand& command, Clock::time_point now) {
  const char* name = command.actuator == Actuator::Heater ? "cmd_heater"
                     : command.actuator == Actuator::Fan  ? "cmd_fan"
                                                          : "cmd_led";
  db_->setValue(name, command.on ? 1 : 0);
  if (command.actuator != Actuator::Light) {
    climate_->command(command.actuator, command.on, now, command.duration);
    return;
  }
  gpio_->setLed(command.on);
  if (command.on) ledManualUntil_ = now + command.duration; else ledManualUntil_.reset();
  ledOn_ = command.on;
  std::cout << "LED " << (ledOn_ ? "ON" : "OFF") << std::endl;
}

void SmartCoop::recordSwitches() {
  const struct { const char* name; bool on; bool& previous; } devices[] = {
      {"heater", climate_->isOn(Actuator::Heater), heaterWasOn_},
      {"fan", climate_->isOn(Actuator::Fan), fanWasOn_},
      {"led", ledOn_, ledWasOn_}};
  for (const auto& d : devices) {
    if (d.on == d.previous) continue;
    db_->setValue(std::string(d.name) + "_switched", d.on ? 1 : 0);
    d.previous = d.on;
  }
}

void SmartCoop::recordTemperature(const std::optional<double>& temperature) {
  db_->setValue("temperature_read_ok", temperature ? 1 : 0);
  if (!temperature) return;
  db_->setValue("temperature_c", *temperature);
  std::cout << "Temperature " << *temperature << " C" << std::endl;
  mqtt_->publishTemperature(*temperature);
}

void SmartCoop::readLight() {
  const auto lux = light_->readLux();
  db_->setValue("lux_read_ok", lux ? 1 : 0);
  if (!lux) {
    std::cerr << "Light read failed" << std::endl;
    return;
  }
  db_->setValue("lux", *lux);
  std::cout << "Light " << *lux << " lux" << std::endl;
  mqtt_->publishLux(*lux);
  if (ledManualUntil_ && lastLightRead_ && *lastLightRead_ < *ledManualUntil_) return;
  ledManualUntil_.reset();
  const bool shouldBeOn = *lux < config_.luxLedThreshold;
  if (shouldBeOn != ledOn_) {
    gpio_->setLed(shouldBeOn);
    ledOn_ = shouldBeOn;
    std::cout << "LED " << (ledOn_ ? "ON" : "OFF") << std::endl;
  }
}

void SmartCoop::recordMetrics() {
  for (const Metric& metric : metrics_->read()) db_->setValue(metric.name, metric.value);
}

void SmartCoop::handOffWhenDue(Clock::time_point now) {
  if (upload_.valid() && upload_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    try {
      upload_.get();
    } catch (const std::exception& e) {
      std::cerr << "Database upload failed: " << e.what() << std::endl;
    }
  }
  if (!upload_.valid() && now - *lastHandOff_ >= intervals_.upload) {
    upload_ = db_->handOff();
    lastHandOff_ = now;
  }
}

void SmartCoop::flushDatabase() noexcept {
  try {
    if (upload_.valid()) upload_.get();
  } catch (const std::exception& e) {
    std::cerr << "Database upload failed: " << e.what() << std::endl;
  }
  try {
    auto last = db_->handOff();
    if (last.valid()) last.get();
  } catch (const std::exception& e) {
    std::cerr << "Final database upload failed: " << e.what() << std::endl;
  }
}

void SmartCoop::shutdown() noexcept {
  bool ledOff = false;
  bool climateOff = false;
  try {
    gpio_->setLed(false);
    ledOn_ = false;
    ledOff = true;
    std::cout << "LED OFF" << std::endl;
  } catch (const std::exception& e) {
    std::cerr << "LED switch-off failed: " << e.what() << std::endl;
  }
  try {
    climate_->shutdown();
    climateOff = true;
  } catch (const std::exception& e) {
    std::cerr << "Climate shutdown failed: " << e.what() << std::endl;
  }
  try {
    if (climateOff) {
      mqtt_->publishActuatorState(Actuator::Heater, false);
      mqtt_->publishActuatorState(Actuator::Fan, false);
    }
    if (ledOff) mqtt_->publishActuatorState(Actuator::Light, false);
  } catch (const std::exception& e) {
    std::cerr << "Final MQTT state publish failed: " << e.what() << std::endl;
  }
  try {
    recordSwitches();
  } catch (const std::exception& e) {
    std::cerr << "Recording the switch-off failed: " << e.what() << std::endl;
  }
  flushDatabase();
}

void SmartCoop::run(const std::atomic<bool>& keepRunning) {
  // Runs on every way out of the loop: a stop request or an exception.
  struct ShutdownGuard {
    SmartCoop& coop;
    ~ShutdownGuard() { coop.shutdown(); }
  } guard{*this};

  SystemdWatchdog::ready();
  while (keepRunning) {
    step(Clock::now());
    SystemdWatchdog::heartbeat();
    // Sleep in short slices so a stop request is noticed quickly.
    const auto wakeAt = Clock::now() + LOOP_PERIOD;
    while (keepRunning && Clock::now() < wakeAt) std::this_thread::sleep_for(STOP_POLL);
  }
}
