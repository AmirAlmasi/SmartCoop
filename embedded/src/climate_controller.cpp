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
  auto temperature = sensor_->readCelsius();
  evaluate(temperature, now);
  return temperature;
}

void ClimateController::evaluate(const std::optional<double>& temperature, Clock::time_point now) {
  if (!temperature) std::cerr << "Temperature read failed" << std::endl;
  const bool cold = temperature && *temperature < limits_.minC;
  const bool hot = temperature && *temperature > limits_.maxC;
  if (cold && fan_.on && !fan_.manual) switchOff(fan_);
  if (hot && heater_.on && !heater_.manual) switchOff(heater_);
  update(heater_, fan_, cold, now);
  update(fan_, heater_, hot, now);
}

void ClimateController::update(Channel& channel, const Channel& other, bool needed,
                               Clock::time_point now) {
  if (channel.manual && now < channel.manualUntil) return;
  if (channel.manual) channel.manual = false;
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

bool ClimateController::isOn(Actuator actuator) const {
  if (actuator == Actuator::Heater) return heater_.on;
  if (actuator == Actuator::Fan) return fan_.on;
  return false;
}

void ClimateController::command(Actuator actuator, bool on, Clock::time_point now, Clock::duration manualDuration) {
  if (actuator == Actuator::Light) return;  // the coop light is not a climate device
  Channel& channel = actuator == Actuator::Heater ? heater_ : fan_;
  Channel& other = actuator == Actuator::Heater ? fan_ : heater_;
  if (on) {
    if (other.on) switchOff(other);
    other.manual = false;
    if (!channel.on) switchOn(channel, now);
    channel.manual = true;
    channel.manualUntil = now + (manualDuration > Clock::duration::zero() ? manualDuration : limits_.runTime);
  } else {
    channel.manual = false;
    if (channel.on) switchOff(channel);
  }
}

void ClimateController::setLimits(double minC, double maxC, Clock::duration runTime) {
  limits_.minC = minC;
  limits_.maxC = maxC;
  limits_.runTime = std::chrono::duration_cast<std::chrono::seconds>(runTime);
}

void ClimateController::shutdown() {
  for (Channel* channel : {&heater_, &fan_}) {
    try {
      channel->relay->setOn(false);
    } catch (const std::exception& e) {
      std::cerr << channel->name << " switch-off failed: " << e.what() << std::endl;
    }
    channel->on = false;
    channel->manual = false;
  }
  std::cout << "Heater OFF, Fan OFF" << std::endl;
}
