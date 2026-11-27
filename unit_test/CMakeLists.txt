find_package(GTest REQUIRED)

enable_testing()

# Links only the hardware-free production code (no lgpio, no factory): every
# dependency of the object under test is a mock injected through its constructor.
add_executable(coop_unit_tests
  sum_test.cpp
  gpio_handler_test.cpp
  linux_system_metrics_test.cpp
  mqtt_gateway_test.cpp
  paho_mqtt_client_test.cpp
  file_sender_test.cpp
  relay_test.cpp
  climate_controller_test.cpp
  database_handler_test.cpp
  smart_coop_test.cpp
  ../embedded/src/test.cpp)
target_include_directories(coop_unit_tests PRIVATE mocks)
target_link_libraries(coop_unit_tests PRIVATE smart_coop_core GTest::gmock_main)
add_test(NAME unit_tests COMMAND coop_unit_tests)
