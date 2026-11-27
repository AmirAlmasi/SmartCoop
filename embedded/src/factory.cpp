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

namespace {
// Configuration for now; a config object will replace these later.
constexpr int LED_PIN = 17;     // BCM17
constexpr int FAN_PIN = 18;     // BCM18, relay IN1
constexpr int HEATER_PIN = 23;  // BCM23, relay IN2
constexpr int DHT11_PIN = 4;    // BCM4
constexpr ClimateController::Limits CLIMATE_LIMITS{24.0, 25.0, std::chrono::seconds{5}};
constexpr std::chrono::seconds LIGHT_INTERVAL{5};
constexpr std::chrono::seconds METRICS_INTERVAL{5};
constexpr std::chrono::seconds UPLOAD_INTERVAL{5};
constexpr const char* DATABASE_PATH = "smartcoop_database.db";

// Placeholder MQTT settings until the real topics are defined.
constexpr const char* MQTT_URI = "tcp://127.0.0.1:1883";
constexpr const char* MQTT_CLIENT_ID = "smartcoop-embedded";
const MqttGateway::Topics MQTT_TOPICS{"smartcoop/sensors/temperature", "smartcoop/sensors/lux",
                                      "smartcoop/actuators/heater/set",
                                      "smartcoop/actuators/fan/set",
                                      "smartcoop/actuators/light/set",
                                      "smartcoop/actuators/heater/state",
                                      "smartcoop/actuators/fan/state",
                                      "smartcoop/actuators/light/state"};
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

std::unique_ptr<IFileSender> Factory::createFileSender() { return std::make_unique<FileSender>(); }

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
      SmartCoop::Intervals{LIGHT_INTERVAL, METRICS_INTERVAL, UPLOAD_INTERVAL});
}
