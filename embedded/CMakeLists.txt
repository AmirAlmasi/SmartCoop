find_package(SQLiteCpp REQUIRED)
find_package(Threads REQUIRED)
find_package(CURL REQUIRED)
find_package(PahoMqttCpp REQUIRED)

# Everything that does not need the hardware library: unit tests link this.
add_library(smart_coop_core STATIC
  src/climate_controller.cpp
  src/database_handler.cpp
  src/file_sender.cpp
  src/gpio_handler.cpp
  src/mqtt_gateway.cpp
  src/paho_mqtt_client.cpp
  src/linux_system_metrics.cpp
  src/relay.cpp
  src/smart_coop.cpp
  src/systemd_watchdog.cpp)
target_include_directories(smart_coop_core PUBLIC header)
target_link_libraries(smart_coop_core PUBLIC SQLiteCpp Threads::Threads PahoMqttCpp::paho-mqttpp3 CURL::libcurl)

# Production only: the real hardware classes and the factory that wires the real objects.
add_library(smart_coop_platform STATIC
  src/bh1750_sensor.cpp
  src/dht11_sensor.cpp
  src/real_lgpio.cpp
  src/factory.cpp)
target_link_libraries(smart_coop_platform PUBLIC smart_coop_core lgpio)

add_executable(smart_coop src/main.cpp)
target_link_libraries(smart_coop PRIVATE smart_coop_platform)

install(TARGETS smart_coop RUNTIME DESTINATION bin)
install(FILES ${CMAKE_SOURCE_DIR}/systemd/smart-coop.service
        DESTINATION lib/systemd/system)
