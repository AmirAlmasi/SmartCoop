#pragma once

#include <memory>

#include "i_climate_controller.hpp"
#include "i_database_handler.hpp"
#include "i_file_sender.hpp"
#include "i_gpio_handler.hpp"
#include "i_light_sensor.hpp"
#include "i_lgpio.hpp"
#include "i_mqtt_gateway.hpp"
#include "i_system_metrics.hpp"
#include "i_relay.hpp"
#include "i_temperature_sensor.hpp"
#include "smart_coop.hpp"

// Production wiring: creates the real objects and passes them to each other's
// constructors. Unit tests do not use it; they inject mocks directly.
class Factory {
 public:
  static std::unique_ptr<ILgpio> createLgpio();
  static std::unique_ptr<IGpioHandler> createGpioHandler();
  static std::unique_ptr<IRelay> createRelay(int pin);
  static std::unique_ptr<ITemperatureSensor> createTemperatureSensor();
  static std::unique_ptr<IClimateController> createClimateController();
  static std::unique_ptr<ILightSensor> createLightSensor();
  static std::unique_ptr<IMqttGateway> createMqttGateway();
  static std::unique_ptr<ISystemMetrics> createSystemMetrics();
  static std::unique_ptr<IFileSender> createFileSender();
  static std::unique_ptr<IDatabaseHandler> createDatabaseHandler();
  static std::unique_ptr<SmartCoop> createSmartCoop();
};
