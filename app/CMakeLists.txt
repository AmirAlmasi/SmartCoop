find_package(SQLiteCpp REQUIRED)
find_package(Threads REQUIRED)
find_package(CURL REQUIRED)

# Everything that does not need the hardware library: unit tests link this.
add_library(smart_coop_core STATIC
  src/database_handler.cpp
  src/file_sender.cpp
  src/gpio_handler.cpp
  src/smart_coop.cpp)
target_include_directories(smart_coop_core PUBLIC header)
target_link_libraries(smart_coop_core PUBLIC SQLiteCpp Threads::Threads CURL::libcurl)
