#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "linux_system_metrics.hpp"

namespace fs = std::filesystem;
using ::testing::DoubleNear;

// A fake /proc and /sys tree in a temp directory, so the parsing is checked with known numbers.
class LinuxSystemMetricsTest : public ::testing::Test {
 protected:
  LinuxSystemMetricsTest() : root_(fs::temp_directory_path() / "smartcoop_metrics_test") {
    fs::remove_all(root_);
    fs::create_directories(root_);
  }
  ~LinuxSystemMetricsTest() override { fs::remove_all(root_); }

  void write(const std::string& path, const std::string& content) {
    fs::create_directories((root_ / path.substr(1)).parent_path());
    std::ofstream(root_ / path.substr(1)) << content;
  }

  std::map<std::string, double> read(LinuxSystemMetrics& metrics) {
    std::map<std::string, double> values;
    for (const Metric& m : metrics.read()) values[m.name] = m.value;
    return values;
  }

  fs::path root_;
};

TEST_F(LinuxSystemMetricsTest, ParsesTemperatureFrequencyLoadUptimeAndMemory) {
  write("/sys/class/thermal/thermal_zone0/temp", "47225\n");
  write("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq", "1800000\n");
  write("/proc/loadavg", "0.50 0.25 0.10 1/328 6642\n");
  write("/proc/uptime", "6455.66 24597.23\n");
  write("/proc/meminfo",
        "MemTotal:        4000000 kB\nMemFree:          100000 kB\nMemAvailable:    3000000 kB\n"
        "SwapTotal:       2097152 kB\nSwapFree:        1048576 kB\n");
  LinuxSystemMetrics metrics(root_.string());

  const auto v = read(metrics);
  EXPECT_THAT(v.at("cpu_temp_c"), DoubleNear(47.225, 1e-9));
  EXPECT_THAT(v.at("cpu_freq_mhz"), DoubleNear(1800.0, 1e-9));
  EXPECT_THAT(v.at("load_1m"), DoubleNear(0.50, 1e-9));
  EXPECT_THAT(v.at("load_5m"), DoubleNear(0.25, 1e-9));
  EXPECT_THAT(v.at("load_15m"), DoubleNear(0.10, 1e-9));
  EXPECT_THAT(v.at("uptime_s"), DoubleNear(6455.66, 1e-9));
  EXPECT_THAT(v.at("mem_used_percent"), DoubleNear(25.0, 1e-9));
  EXPECT_THAT(v.at("mem_available_mb"), DoubleNear(3000000.0 / 1024.0, 1e-6));
  EXPECT_THAT(v.at("swap_used_mb"), DoubleNear(1024.0, 1e-9));
}

TEST_F(LinuxSystemMetricsTest, CpuUsageIsTheChangeSinceThePreviousReadSoTheFirstReadHasNone) {
  write("/proc/stat", "cpu  100 0 100 800 0 0 0 0 0 0\ncpu0 1 2 3 4\n");
  LinuxSystemMetrics metrics(root_.string());
  EXPECT_EQ(read(metrics).count("cpu_usage_percent"), 0u);

  // +300 busy (user 200 + system 100), +100 idle: 75 % busy
  write("/proc/stat", "cpu  300 0 200 900 0 0 0 0 0 0\ncpu0 1 2 3 4\n");
  EXPECT_THAT(read(metrics).at("cpu_usage_percent"), DoubleNear(75.0, 1e-9));
}

TEST_F(LinuxSystemMetricsTest, IoWaitCountsAsIdleTime) {
  write("/proc/stat", "cpu  0 0 0 100 0 0 0 0\n");
  LinuxSystemMetrics metrics(root_.string());
  read(metrics);

  write("/proc/stat", "cpu  0 0 0 100 100 0 0 0\n");  // 100 ticks passed, all waiting for I/O
  EXPECT_THAT(read(metrics).at("cpu_usage_percent"), DoubleNear(0.0, 1e-9));
}

TEST_F(LinuxSystemMetricsTest, MetricsWhoseFilesAreMissingAreLeftOutInsteadOfFailing) {
  write("/proc/loadavg", "1.00 2.00 3.00 1/1 1\n");
  LinuxSystemMetrics metrics(root_.string());

  const auto v = read(metrics);
  EXPECT_EQ(v.at("load_1m"), 1.0);
  EXPECT_EQ(v.count("cpu_temp_c"), 0u);
  EXPECT_EQ(v.count("mem_used_percent"), 0u);
  EXPECT_EQ(v.count("cpu_freq_mhz"), 0u);
}

TEST_F(LinuxSystemMetricsTest, OnTheRealSystemTheMainMetricsAreAvailableAndSensible) {
  LinuxSystemMetrics metrics;

  const auto v = read(metrics);
  EXPECT_GT(v.at("uptime_s"), 0.0);
  EXPECT_GE(v.at("mem_used_percent"), 0.0);
  EXPECT_LE(v.at("mem_used_percent"), 100.0);
  EXPECT_GT(v.at("process_rss_mb"), 0.0);
  EXPECT_GT(v.at("disk_free_mb"), 0.0);
}
