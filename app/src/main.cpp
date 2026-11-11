#include <exception>
#include <iostream>

#include "factory.hpp"

int main() {
  try {
    Factory::createSmartCoop()->run();
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 1;
  }
  return 0;
}
