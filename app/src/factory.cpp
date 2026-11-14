#include "factory.hpp"

#include <chrono>

#include "database_handler.hpp"
#include "file_sender.hpp"
#include "gpio_handler.hpp"
#include "real_lgpio.hpp"

namespace {
// Configuration for now; a config object will replace these later.
constexpr int LED_PIN = 17;  // BCM17, physical pin 11
constexpr std::chrono::seconds UPLOAD_INTERVAL{5};
constexpr const char* DATABASE_PATH = "smartcoop_database.db";
constexpr const char* UPLOAD_URL = "http://100.103.248.98:8000/upload";
}  // namespace

std::unique_ptr<ILgpio> Factory::createLgpio() { return std::make_unique<RealLgpio>(); }

std::unique_ptr<IGpioHandler> Factory::createGpioHandler() {
  return std::make_unique<GpioHandler>(createLgpio(), LED_PIN);
}

std::unique_ptr<IFileSender> Factory::createFileSender() {
  return std::make_unique<FileSender>(UPLOAD_URL);
}



std::unique_ptr<IDatabaseHandler> Factory::createDatabaseHandler() {
  return std::make_unique<DatabaseHandler>(DATABASE_PATH, createFileSender());
}

std::unique_ptr<SmartCoop> Factory::createSmartCoop() {
  return std::make_unique<SmartCoop>(createGpioHandler(), createDatabaseHandler(), UPLOAD_INTERVAL);
}
