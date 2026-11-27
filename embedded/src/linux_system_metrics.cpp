#include "linux_system_metrics.hpp"

#include <sys/statvfs.h>

#include <fstream>
#include <map>
#include <sstream>
#include <utility>

namespace {
constexpr double KB_PER_MB = 1024.0;
}

LinuxSystemMetrics::LinuxSystemMetrics(std::string root) : root_(std::move(root)) {}

std::optional<std::string> LinuxSystemMetrics::file(const std::string& path) const {
  std::ifstream in(root_ + path);
  if (!in) return std::nullopt;
  std::ostringstream content;
  content << in.rdbuf();
  return content.str();
}

std::vector<Metric> LinuxSystemMetrics::read() {
  std::vector<Metric> metrics;
  cpuUsage(metrics);
  load(metrics);
  memory(metrics);
  singleValues(metrics);
  disk(metrics);
  return metrics;
}

void LinuxSystemMetrics::cpuUsage(std::vector<Metric>& out) {
  const auto stat = file("/proc/stat");
  if (!stat) return;
  std::istringstream line(*stat);
  std::string label;
  std::uint64_t user = 0, nice = 0, system = 0, idle = 0, iowait = 0, irq = 0, softirq = 0, steal = 0;
  if (!(line >> label >> user >> nice >> system >> idle >> iowait >> irq >> softirq >> steal) ||
      label != "cpu") {
    return;
  }
  const CpuTimes now{idle + iowait, user + nice + system + idle + iowait + irq + softirq + steal};
  if (previousCpu_ && now.total > previousCpu_->total) {
    const double busy = 1.0 - double(now.idle - previousCpu_->idle) / double(now.total - previousCpu_->total);
    out.push_back({"cpu_usage_percent", 100.0 * busy});
  }
  previousCpu_ = now;
}

void LinuxSystemMetrics::load(std::vector<Metric>& out) const {
  const auto content = file("/proc/loadavg");
  if (!content) return;
  std::istringstream in(*content);
  double one = 0, five = 0, fifteen = 0;
  if (!(in >> one >> five >> fifteen)) return;
  out.push_back({"load_1m", one});
  out.push_back({"load_5m", five});
  out.push_back({"load_15m", fifteen});
}

void LinuxSystemMetrics::memory(std::vector<Metric>& out) const {
  const auto content = file("/proc/meminfo");
  if (!content) return;
  std::map<std::string, double> kb;
  std::istringstream in(*content);
  std::string key;
  double value = 0;
  std::string rest;
  while (in >> key >> value) {
    std::getline(in, rest);  // the unit
    kb[key] = value;
  }
  if (kb.count("MemTotal:") && kb.count("MemAvailable:") && kb["MemTotal:"] > 0) {
    out.push_back({"mem_used_percent", 100.0 * (1.0 - kb["MemAvailable:"] / kb["MemTotal:"])});
    out.push_back({"mem_available_mb", kb["MemAvailable:"] / KB_PER_MB});
  }
  if (kb.count("SwapTotal:") && kb.count("SwapFree:")) {
    out.push_back({"swap_used_mb", (kb["SwapTotal:"] - kb["SwapFree:"]) / KB_PER_MB});
  }
}

void LinuxSystemMetrics::singleValues(std::vector<Metric>& out) const {
  if (const auto temp = file("/sys/class/thermal/thermal_zone0/temp")) {
    out.push_back({"cpu_temp_c", std::stod(*temp) / 1000.0});
  }
  if (const auto freq = file("/sys/devices/system/cpu/cpu0/cpufreq/scaling_cur_freq")) {
    out.push_back({"cpu_freq_mhz", std::stod(*freq) / 1000.0});
  }
  if (const auto uptime = file("/proc/uptime")) {
    out.push_back({"uptime_s", std::stod(*uptime)});
  }
  if (const auto status = file("/proc/self/status")) {
    const auto at = status->find("VmRSS:");
    if (at != std::string::npos) {
      out.push_back({"process_rss_mb", std::stod(status->substr(at + 6)) / KB_PER_MB});
    }
  }
}

void LinuxSystemMetrics::disk(std::vector<Metric>& out) const {
  struct statvfs fs {};
  if (statvfs(root_.empty() ? "/" : root_.c_str(), &fs) != 0) return;
  out.push_back({"disk_free_mb", double(fs.f_bavail) * double(fs.f_frsize) / (KB_PER_MB * KB_PER_MB)});
}
