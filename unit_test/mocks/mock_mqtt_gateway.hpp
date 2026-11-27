#pragma once

#include <gmock/gmock.h>

#include "i_mqtt_gateway.hpp"

class MockMqttGateway : public IMqttGateway {
 public:
  MOCK_METHOD(std::vector<ActuatorCommand>, step, (Clock::time_point now), (override));
  MOCK_METHOD(void, publishTemperature, (double), (override));
  MOCK_METHOD(void, publishLux, (double), (override));
  MOCK_METHOD(void, publishActuatorState, (Actuator, bool), (override));
};
