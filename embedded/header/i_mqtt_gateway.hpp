#pragma once

#include <chrono>
#include <vector>

#include "i_climate_controller.hpp"

struct ActuatorCommand {
  Actuator actuator;
  bool on;
};

// The coop's side of the MQTT conversation: publishes sensor readings and collects the
// actuator commands that arrived since the last call.
class IMqttGateway {
 public:
  using Clock = std::chrono::steady_clock;

  virtual ~IMqttGateway() = default;

  // Keeps the broker connection (and the subscriptions) alive and returns the commands
  // received since the last call.
  virtual std::vector<ActuatorCommand> step(Clock::time_point now) = 0;
  virtual void publishTemperature(double celsius) = 0;
  virtual void publishLux(double lux) = 0;
  virtual void publishActuatorState(Actuator actuator, bool on) = 0;
};
