#pragma once

#include <chrono>
#include <memory>
#include <optional>

#include "i_climate_controller.hpp"
#include "i_relay.hpp"
#include "i_temperature_sensor.hpp"

// Keeps the temperature between minC and maxC: below minC the heater runs, above maxC the
// fan runs, each for runTime per trigger (re-triggered while it is still needed). The
// heater and the fan are never on at the same time.
class ClimateController : public IClimateController {
 public:
  struct Limits {
    double minC;
    double maxC;
    std::chrono::seconds runTime;
  };

  ClimateController(std::unique_ptr<ITemperatureSensor> sensor, std::unique_ptr<IRelay> heater,
                    std::unique_ptr<IRelay> fan, Limits limits);

  std::optional<double> step(Clock::time_point now) override;
  void command(Actuator actuator, bool on, Clock::time_point now, Clock::duration manualDuration = Clock::duration::zero()) override;
  void evaluate(const std::optional<double>& temperature, Clock::time_point now) override;
  bool isOn(Actuator actuator) const override;
  void setLimits(double minC, double maxC, Clock::duration runTime) override;
  void shutdown() override;

 private:
  struct Channel {
    std::unique_ptr<IRelay> relay;
    const char* name;
    bool on = false;
    bool manual = false;  // switched on by command(): automatic control ignores it
    Clock::time_point offAt{};
    Clock::time_point manualUntil{};
  };

  // .needed.: the reading asks for this device.
  void update(Channel& channel, const Channel& other, bool needed, Clock::time_point now);
  void switchOn(Channel& channel, Clock::time_point now);
  void switchOff(Channel& channel);

  std::unique_ptr<ITemperatureSensor> sensor_;
  Channel heater_;
  Channel fan_;
  Limits limits_;
};
