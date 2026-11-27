#include "factory.hpp"

#include <chrono>

#include "bh1750_sensor.hpp"
#include "climate_controller.hpp"
#include "database_handler.hpp"
#include "dht11_sensor.hpp"
#include "file_sender.hpp"
#include "gpio_handler.hpp"
#include "linux_system_metrics.hpp"
#include "mqtt_gateway.hpp"
#include "paho_mqtt_client.hpp"
#include "real_lgpio.hpp"
#include "relay.hpp"
#include "coop_config.hpp"

namespace {
// Configuration for now; a config object will replace these later.
constexpr int LED_PIN = 17;     // BCM17
constexpr int FAN_PIN = 18;     // BCM18, relay IN1
constexpr int HEATER_PIN = 23;  // BCM23, relay IN2
constexpr int DHT11_PIN = 4;    // BCM4
constexpr CoopConfig DEFAULT_CONFIG{};
constexpr ClimateController::Limits CLIMATE_LIMITS{DEFAULT_CONFIG.temperatureMinC, DEFAULT_CONFIG.temperatureMaxC, DEFAULT_CONFIG.climateRunTime};
constexpr std::chrono::seconds LIGHT_INTERVAL{DEFAULT_CONFIG.lightInterval};
constexpr std::chrono::seconds METRICS_INTERVAL{DEFAULT_CONFIG.metricsInterval};
constexpr std::chrono::seconds UPLOAD_INTERVAL{DEFAULT_CONFIG.uploadInterval};
constexpr const char* DATABASE_PATH = "smartcoop_database.db";
constexpr const char* HTTP_UPLOAD_URL = "http://100.100.13.120:8000/upload";

// MQTT contract shared with server/server.py.
constexpr const char* MQTT_URI = "tcp://100.100.13.120:1883";
constexpr const char* MQTT_CLIENT_ID = "smartcoop-embedded";
const MqttGateway::Topics MQTT_TOPICS{"sensors/temp", "sensors/lux",
                                      "actuators/heater",
                                      "actuators/fan",
                                      "actuators/led",
                                      "actuators/heater/state",
                                      "actuators/fan/state",
                                      "actuators/led/state"};
constexpr std::chrono::seconds MQTT_RECONNECT_INTERVAL{5};
}  // namespace

std::unique_ptr<ILgpio> Factory::createLgpio() { return std::make_unique<RealLgpio>(); }

std::unique_ptr<IGpioHandler> Factory::createGpioHandler() {
  return std::make_unique<GpioHandler>(createLgpio(), LED_PIN);
}

std::unique_ptr<IRelay> Factory::createRelay(int pin) {
  return std::make_unique<Relay>(createLgpio(), pin);
}

std::unique_ptr<ITemperatureSensor> Factory::createTemperatureSensor() {
  return std::make_unique<Dht11Sensor>(DHT11_PIN);
}

std::unique_ptr<IClimateController> Factory::createClimateController() {
  return std::make_unique<ClimateController>(createTemperatureSensor(), createRelay(HEATER_PIN),
                                             createRelay(FAN_PIN), CLIMATE_LIMITS);
}

std::unique_ptr<ILightSensor> Factory::createLightSensor() { return std::make_unique<Bh1750Sensor>(); }

std::unique_ptr<IMqttGateway> Factory::createMqttGateway() {
  return std::make_unique<MqttGateway>(std::make_unique<PahoMqttClient>(MQTT_URI, MQTT_CLIENT_ID),
                                       MQTT_TOPICS, MQTT_RECONNECT_INTERVAL);
}

std::unique_ptr<IFileSender> Factory::createFileSender() { return std::make_unique<FileSender>(HTTP_UPLOAD_URL); }

std::unique_ptr<IDatabaseHandler> Factory::createDatabaseHandler() {
  return std::make_unique<DatabaseHandler>(DATABASE_PATH, createFileSender());
}

std::unique_ptr<ISystemMetrics> Factory::createSystemMetrics() {
  return std::make_unique<LinuxSystemMetrics>();
}

std::unique_ptr<SmartCoop> Factory::createSmartCoop() {
  auto db = createDatabaseHandler();
  // The settings in force are part of every batch of data, so the readings can be interpreted.
  db->setValue("config_temp_min_c", CLIMATE_LIMITS.minC);
  db->setValue("config_temp_max_c", CLIMATE_LIMITS.maxC);
  db->setValue("config_run_time_s", CLIMATE_LIMITS.runTime.count());
  db->setValue("config_light_interval_s", LIGHT_INTERVAL.count());
  db->setValue("config_metrics_interval_s", METRICS_INTERVAL.count());
  db->setValue("config_upload_interval_s", UPLOAD_INTERVAL.count());
  return std::make_unique<SmartCoop>(
      createGpioHandler(), std::move(db), createClimateController(), createLightSensor(),
      createMqttGateway(), createSystemMetrics(),
      SmartCoop::Intervals{LIGHT_INTERVAL, METRICS_INTERVAL, UPLOAD_INTERVAL}, DEFAULT_CONFIG);
}
