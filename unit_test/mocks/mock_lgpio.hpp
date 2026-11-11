#pragma once

#include <gmock/gmock.h>

#include "i_lgpio.hpp"

class MockLgpio : public ILgpio {
 public:
  MOCK_METHOD(int, gpiochipOpen, (int gpioDev), (override));
  MOCK_METHOD(int, gpiochipClose, (int handle), (override));
  MOCK_METHOD(int, gpioClaimOutput, (int handle, int lFlags, int gpio, int level), (override));
  MOCK_METHOD(int, gpioWrite, (int handle, int gpio, int level), (override));
  MOCK_METHOD(const char*, errorText, (int error), (override));
};
