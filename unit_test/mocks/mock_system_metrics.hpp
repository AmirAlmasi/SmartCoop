#pragma once

#include <gmock/gmock.h>

#include "i_system_metrics.hpp"

class MockSystemMetrics : public ISystemMetrics {
 public:
  MOCK_METHOD(std::vector<Metric>, read, (), (override));
};
