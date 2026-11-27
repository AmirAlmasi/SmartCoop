#pragma once

#include <string>
#include <vector>

struct Metric {
  std::string name;
  double value;
};

// A snapshot of how the computer running the coop is doing (CPU, memory, temperature ...).
// Metrics that cannot be read are left out.
class ISystemMetrics {
 public:
  virtual ~ISystemMetrics() = default;
  virtual std::vector<Metric> read() = 0;
};
