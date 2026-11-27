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
    std::string light;
    std::string heaterSet;
    std::string fanSet;
  };

  MqttGateway(std::unique_ptr<IMqttClient> client, Topics topics,
              std::chrono::seconds reconnectInterval);
  ~MqttGateway() override;

  std::vector<ActuatorCommand> step(Clock::time_point now) override;
  void publishTemperature(double celsius) override;
  void publishLight(double lux) override;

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
};
