#include <curl/curl.h>
#include <exception>
#include <iostream>

#include "factory.hpp"

int main() {
  try {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    Factory::createSmartCoop()->run();
  } catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    curl_global_cleanup();
    return 1;
  }
  curl_global_cleanup();
  return 0;
}
