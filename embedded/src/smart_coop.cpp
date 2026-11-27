#include "smart_coop.hpp"

#include <cmath>
#include <iostream>
#include <thread>
#include <utility>

namespace {
constexpr std::chrono::seconds LOOP_PERIOD{1};
constexpr std::chrono::milliseconds STOP_POLL{50};
}

SmartCoop::SmartCoop(std::unique_ptr<IGpioHandler> gpio, std::unique_ptr<IDatabaseHandler> db,
                     std::unique_ptr<IClimateController> climate, std::unique_ptr<ILightSensor> light, std::unique_ptr<IMqttGateway> mqtt,
                     std::chrono::seconds lightInterval, std::chrono::seconds uploadInterval)
    : gpio_(std::move(gpio)),
      db_(std::move(db)),
      climate_(std::move(climate)),
      light_(std::move(light)),
      mqtt_(std::move(mqtt)),
      lightInterval_(lightInterval),
      uploadInterval_(uploadInterval) {}

void SmartCoop::step(Clock::time_point now) {
  if (!lastHandOff_) lastHandOff_ = now;

  for (const auto& command : mqtt_->step(now)) apply(command, now);

  db_->setValue("led", ledOn_ ? 1 : 0);

  if (const auto temperature = climate_->step(now)) {
    db_->setValue("temperature_x10", static_cast<int>(std::lround(*temperature * 10)));
    std::cout << "Temperature " << *temperature << " C" << std::endl;
    mqtt_->publishTemperature(*temperature);
  }

  mqtt_->publishActuatorState(Actuator::Heater, climate_->isOn(Actuator::Heater));
  mqtt_->publishActuatorState(Actuator::Fan, climate_->isOn(Actuator::Fan));
  mqtt_->publishActuatorState(Actuator::Light, ledOn_);

  if (!lastLightRead_ || now - *lastLightRead_ >= lightInterval_) {
    lastLightRead_ = now;
    if (const auto lux = light_->readLux()) {
      db_->setValue("lux", static_cast<int>(std::lround(*lux)));
      std::cout << "Light " << *lux << " lux" << std::endl;
      mqtt_->publishLux(*lux);
    } else {
      std::cerr << "Light read failed" << std::endl;
    }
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

void SmartCoop::apply(const ActuatorCommand& command, Clock::time_point now) {
  if (command.actuator != Actuator::Light) {
    climate_->command(command.actuator, command.on, now);
    return;
  }
  gpio_->setLed(command.on);
  ledOn_ = command.on;
  std::cout << "LED " << (ledOn_ ? "ON" : "OFF") << std::endl;
}

void SmartCoop::shutdown() noexcept {
  try {
    gpio_->setLed(false);
    ledOn_ = false;
    std::cout << "LED OFF" << std::endl;
  } catch (const std::exception& e) {
    std::cerr << "LED switch-off failed: " << e.what() << std::endl;
  }
  try {
    climate_->shutdown();
  } catch (const std::exception& e) {
    std::cerr << "Climate shutdown failed: " << e.what() << std::endl;
  }
}

void SmartCoop::run(const std::atomic<bool>& keepRunning) {
  // Runs on every way out of the loop: a stop request or an exception.
  struct ShutdownGuard {
    SmartCoop& coop;
    ~ShutdownGuard() { coop.shutdown(); }
  } guard{*this};

  while (keepRunning) {
    step(Clock::now());
    // Sleep in short slices so a stop request is noticed quickly.
    const auto wakeAt = Clock::now() + LOOP_PERIOD;
    while (keepRunning && Clock::now() < wakeAt) std::this_thread::sleep_for(STOP_POLL);
  }
}
