#pragma once

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include "i_mqtt_client.hpp"
#include "i_mqtt_gateway.hpp"

// Publishes plain-text readings and accepts "ON" / "OFF" on the actuator topics. Any other
// payload is ignored. Messages arrive on the client's thread; they are queued and handed
// out by step() so the actuators are only touched from the main loop.
class MqttGateway : public IMqttGateway {
 public:
  struct Topics {
    std::string temperature;
    std::string lux;
    std::string heaterSet;
    std::string fanSet;
    std::string lightSet;
    std::string heaterState;
    std::string fanState;
    std::string lightState;
    std::string configSet = "smartcoop/config/set";
    std::string configState = "smartcoop/config/state";
  };

  MqttGateway(std::unique_ptr<IMqttClient> client, Topics topics,
              std::chrono::seconds reconnectInterval);
  ~MqttGateway() override;

  std::vector<ActuatorCommand> step(Clock::time_point now) override;
  void publishTemperature(double celsius) override;
  void publishLux(double lux) override;
  void publishActuatorState(Actuator actuator, bool on) override;
  std::optional<CoopConfig> takeConfigUpdate() override;
  void publishConfig(const CoopConfig& config) override;

 private:
  void onMessage(const std::string& topic, const std::string& payload);
  bool ensureConnected(Clock::time_point now);

  std::unique_ptr<IMqttClient> client_;
  Topics topics_;
  std::chrono::seconds reconnectInterval_;
  std::optional<Clock::time_point> nextAttempt_;
  bool subscribed_ = false;
  std::mutex mutex_;
  std::vector<ActuatorCommand> pending_;
  std::optional<CoopConfig> configUpdate_;
  CoopConfig currentConfig_{};
  bool configPublished_ = false;
};
