#pragma once

#include <gmock/gmock.h>

#include "i_gpio_handler.hpp"

class MockGpioHandler : public IGpioHandler {
 public:
  MOCK_METHOD(void, setLed, (bool on), (override));
};
