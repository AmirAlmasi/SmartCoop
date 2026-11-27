#pragma once

#include <mqtt/async_client.h>

#include <string>

#include "i_mqtt_client.hpp"

class PahoMqttClient : public IMqttClient {
 public:
  PahoMqttClient(const std::string& serverUri, const std::string& clientId);
  ~PahoMqttClient() override;

  bool connect() override;
  void disconnect() override;
  bool isConnected() const override;
  bool publish(const std::string& topic, const std::string& payload) override;
  bool subscribe(const std::string& topic) override;
  void setMessageHandler(MessageHandler handler) override;

 private:
  mutable mqtt::async_client client_;
  MessageHandler handler_;
};
