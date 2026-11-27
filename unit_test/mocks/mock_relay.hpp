#pragma once

#include <gmock/gmock.h>

#include "i_relay.hpp"

class MockRelay : public IRelay {
 public:
  MOCK_METHOD(void, setOn, (bool on), (override));
};
