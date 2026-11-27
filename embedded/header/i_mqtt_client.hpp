#pragma once

#include <functional>
#include <string>

class IMqttClient {
 public:
  using MessageHandler = std::function<void(const std::string& topic, const std::string& payload)>;

  virtual ~IMqttClient() = default;
  virtual bool connect() = 0;
  virtual void disconnect() = 0;
  virtual bool isConnected() const = 0;
  virtual bool publish(const std::string& topic, const std::string& payload) = 0;
  virtual bool subscribe(const std::string& topic) = 0;
  // Called for every message received on any subscribed topic.
  virtual void setMessageHandler(MessageHandler handler) = 0;
};
