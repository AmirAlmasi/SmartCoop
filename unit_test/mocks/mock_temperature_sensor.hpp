#pragma once

#include <gmock/gmock.h>

#include "i_temperature_sensor.hpp"

class MockTemperatureSensor : public ITemperatureSensor {
 public:
  MOCK_METHOD(std::optional<double>, readCelsius, (), (override));
};
