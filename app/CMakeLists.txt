find_package(SQLiteCpp REQUIRED)
find_package(Threads REQUIRED)

# Everything that does not need the hardware library: unit tests link this.
add_library(smart_coop_core STATIC
  src/database_handler.cpp
  src/file_sender.cpp
  src/gpio_handler.cpp
  src/smart_coop.cpp)
target_include_directories(smart_coop_core PUBLIC header)
target_link_libraries(smart_coop_core PUBLIC SQLiteCpp Threads::Threads)

# Production only: the real lgpio wrapper and the factory that wires the real objects.
add_library(smart_coop_platform STATIC
  src/real_lgpio.cpp
  src/factory.cpp)
target_link_libraries(smart_coop_platform PUBLIC smart_coop_core lgpio)

add_executable(smart_coop src/main.cpp)
target_link_libraries(smart_coop PRIVATE smart_coop_platform)
