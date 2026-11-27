#include "climate_controller.hpp"

#include <iostream>
#include <utility>

ClimateController::ClimateController(std::unique_ptr<ITemperatureSensor> sensor,
                                     std::unique_ptr<IRelay> heater, std::unique_ptr<IRelay> fan,
                                     Limits limits)
    : sensor_(std::move(sensor)),
      heater_{std::move(heater), "Heater"},
      fan_{std::move(fan), "Fan"},
      limits_(limits) {}

std::optional<double> ClimateController::step(Clock::time_point now) {
  const std::optional<double> temperature = sensor_->readCelsius();
  if (!temperature) std::cerr << "Temperature read failed" << std::endl;

  const bool cold = temperature && *temperature < limits_.minC;
  const bool hot = temperature && *temperature > limits_.maxC;
  // Overshoot: the opposite device is needed now, so stop the running one first.
  if (cold && fan_.on) switchOff(fan_);
  if (hot && heater_.on) switchOff(heater_);
  update(heater_, fan_, cold, now);
  update(fan_, heater_, hot, now);
  return temperature;
}

void ClimateController::update(Channel& channel, const Channel& other, bool needed,
                               Clock::time_point now) {
  if (channel.on) {
    if (now >= channel.offAt) {
      if (needed) {
        channel.offAt = now + limits_.runTime;  // still needed: keep running, no switching
      } else {
        switchOff(channel);
      }
    }
  } else if (needed && !other.on) {
    switchOn(channel, now);
  }
}

void ClimateController::switchOn(Channel& channel, Clock::time_point now) {
  channel.relay->setOn(true);
  channel.on = true;
  channel.offAt = now + limits_.runTime;
  std::cout << channel.name << " ON" << std::endl;
}

void ClimateController::switchOff(Channel& channel) {
  channel.relay->setOn(false);
  channel.on = false;
  std::cout << channel.name << " OFF" << std::endl;
}

void ClimateController::shutdown() {
  for (Channel* channel : {&heater_, &fan_}) {
    try {
      channel->relay->setOn(false);
    } catch (const std::exception& e) {
      std::cerr << channel->name << " switch-off failed: " << e.what() << std::endl;
    }
    channel->on = false;
  }
  std::cout << "Heater OFF, Fan OFF" << std::endl;
}
