#pragma once

#include <gmock/gmock.h>

#include "i_mqtt_client.hpp"

class MockMqttClient : public IMqttClient {
 public:
  MOCK_METHOD(bool, connect, (), (override));
  MOCK_METHOD(void, disconnect, (), (override));
  MOCK_METHOD(bool, isConnected, (), (const, override));
  MOCK_METHOD(bool, publish, (const std::string&, const std::string&), (override));
  MOCK_METHOD(bool, subscribe, (const std::string&), (override));
  MOCK_METHOD(void, setMessageHandler, (MessageHandler), (override));
};
