#include <atomic>
#include <csignal>
#include <exception>
#include <iostream>

#include "factory.hpp"

namespace {
std::atomic<bool> keepRunning{true};
void onSignal(int) { keepRunning = false; }
}  // namespace

int main() {
  std::signal(SIGINT, onSignal);
  std::signal(SIGTERM, onSignal);
  try {
    Factory::createSmartCoop()->run(keepRunning);
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
  }
  return 0;
}
