#pragma once

#include <gmock/gmock.h>

#include "i_light_sensor.hpp"

class MockLightSensor : public ILightSensor {
 public:
  MOCK_METHOD(std::optional<double>, readLux, (), (override));
};
