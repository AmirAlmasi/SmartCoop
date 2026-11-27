#include "mqtt_gateway.hpp"

#include <iostream>
#include <sstream>
#include <utility>

namespace {
std::string format(double value) {
  std::ostringstream out;
  out.precision(1);
  out << std::fixed << value;
  return out.str();
}
}  // namespace

MqttGateway::MqttGateway(std::unique_ptr<IMqttClient> client, Topics topics,
                         std::chrono::seconds reconnectInterval)
    : client_(std::move(client)), topics_(std::move(topics)), reconnectInterval_(reconnectInterval) {
  client_->setMessageHandler(
      [this](const std::string& topic, const std::string& payload) { onMessage(topic, payload); });
}

MqttGateway::~MqttGateway() { client_->disconnect(); }

bool MqttGateway::ensureConnected(Clock::time_point now) {
  if (client_->isConnected()) return true;
  subscribed_ = false;  // a new session has no subscriptions
  if (nextAttempt_ && now < *nextAttempt_) return false;
  nextAttempt_ = now + reconnectInterval_;
  if (!client_->connect()) {
    std::cerr << "MQTT connect failed" << std::endl;
    return false;
  }
  return true;
}

std::vector<ActuatorCommand> MqttGateway::step(Clock::time_point now) {
  if (ensureConnected(now) && !subscribed_) {
    subscribed_ = client_->subscribe(topics_.heaterSet) && client_->subscribe(topics_.fanSet) &&
                  client_->subscribe(topics_.lightSet);
    if (!subscribed_) std::cerr << "MQTT subscribe failed" << std::endl;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  return std::exchange(pending_, {});
}

void MqttGateway::publishTemperature(double celsius) {
  client_->publish(topics_.temperature, format(celsius));
}

void MqttGateway::publishLux(double lux) { client_->publish(topics_.lux, format(lux)); }

void MqttGateway::publishActuatorState(Actuator actuator, bool on) {
  const std::string& topic = actuator == Actuator::Heater ? topics_.heaterState
                             : actuator == Actuator::Fan  ? topics_.fanState
                                                          : topics_.lightState;
  client_->publish(topic, on ? "ON" : "OFF");
}

void MqttGateway::onMessage(const std::string& topic, const std::string& payload) {
  Actuator actuator;
  if (topic == topics_.heaterSet) {
    actuator = Actuator::Heater;
  } else if (topic == topics_.fanSet) {
    actuator = Actuator::Fan;
  } else if (topic == topics_.lightSet) {
    actuator = Actuator::Light;
  } else {
    return;
  }
  if (payload != "ON" && payload != "OFF") {
    std::cerr << "Ignoring command '" << payload << "' on " << topic << std::endl;
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  pending_.push_back({actuator, payload == "ON"});
}
