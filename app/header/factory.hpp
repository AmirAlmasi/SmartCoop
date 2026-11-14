#pragma once

#include <memory>

#include "i_database_handler.hpp"
#include "i_file_sender.hpp"
#include "i_gpio_handler.hpp"
#include "i_lgpio.hpp"
#include "smart_coop.hpp"

// Production wiring: creates the real objects and passes them to each other's
// constructors. Unit tests do not use it; they inject mocks directly.
class Factory {
 public:
  static std::unique_ptr<ILgpio> createLgpio();
  static std::unique_ptr<IGpioHandler> createGpioHandler();
  static std::unique_ptr<IFileSender> createFileSender();
  static std::unique_ptr<IDatabaseHandler> createDatabaseHandler();
  static std::unique_ptr<SmartCoop> createSmartCoop();
};
