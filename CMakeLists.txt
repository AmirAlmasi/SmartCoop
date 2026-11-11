cmake_minimum_required(VERSION 3.10)

project(smart_coop LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(SQLiteCpp REQUIRED)

add_executable(smart_coop main.cpp)
target_link_libraries(smart_coop PRIVATE SQLiteCpp lgpio)
