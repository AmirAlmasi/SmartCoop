#include <atomic>
#include <csignal>
#include <exception>
#include <iostream>

#include <curl/curl.h>

#include "factory.hpp"
#include "systemd_watchdog.hpp"

namespace {
std::atomic<bool> keepRunning{true};
void onSignal(int) { keepRunning = false; }
}  // namespace

int main() {
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);
  if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) {
    std::cerr << "Could not initialize HTTP client" << std::endl;
    return 1;
  }
  try {
    Factory::createSmartCoop()->run(keepRunning);
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    curl_global_cleanup();
    return 1;
  }
  curl_global_cleanup();
  return 0;
}
