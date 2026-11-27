#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "i_system_metrics.hpp"

// Reads /proc and /sys. 'root' is prepended to every path so the parsing can be tested
// against a fake directory tree. CPU usage is the change since the previous read(), so the
// first call has no cpu_usage_percent.
//
// Metrics: cpu_usage_percent, cpu_temp_c, cpu_freq_mhz, load_1m, load_5m, load_15m,
// mem_used_percent, mem_available_mb, swap_used_mb, uptime_s, process_rss_mb, disk_free_mb.
class LinuxSystemMetrics : public ISystemMetrics {
 public:
  explicit LinuxSystemMetrics(std::string root = "");

  std::vector<Metric> read() override;

 private:
  struct CpuTimes {
    std::uint64_t idle;
    std::uint64_t total;
  };

  std::optional<std::string> file(const std::string& path) const;
  void cpuUsage(std::vector<Metric>& out);
  void load(std::vector<Metric>& out) const;
  void memory(std::vector<Metric>& out) const;
  void singleValues(std::vector<Metric>& out) const;
  void disk(std::vector<Metric>& out) const;

  std::string root_;
  std::optional<CpuTimes> previousCpu_;
};
