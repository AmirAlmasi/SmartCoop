foreach(tool dht11_read fan_test heater_test)
  add_executable(${tool} ${tool}.cpp)
  target_link_libraries(${tool} PRIVATE lgpio)
endforeach()

add_executable(mqtt_echo mqtt_echo.cpp)
target_link_libraries(mqtt_echo PRIVATE smart_coop_core)
