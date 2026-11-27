#pragma once

#include <gmock/gmock.h>

#include "i_climate_controller.hpp"

class MockClimateController : public IClimateController {
 public:
  MOCK_METHOD(std::optional<double>, step, (Clock::time_point now), (override));
  MOCK_METHOD(bool, isOn, (Actuator), (const, override));
  MOCK_METHOD(void, command, (Actuator, bool, Clock::time_point), (override));
  MOCK_METHOD(void, shutdown, (), (override));
};
