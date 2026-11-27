#pragma once
#include <chrono>
struct CoopConfig {
  double temperatureMinC = 24.0;
  double temperatureMaxC = 25.0;
  double luxLedThreshold = 3.0;
  std::chrono::seconds climateRunTime{5};
  std::chrono::seconds manualOverride{300};
  std::chrono::seconds temperatureInterval{2};
  std::chrono::seconds lightInterval{5};
  std::chrono::seconds metricsInterval{5};
  std::chrono::seconds uploadInterval{10};
};
