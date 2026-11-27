cmake_minimum_required(VERSION 3.10)

project(smart_coop LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_subdirectory(embedded)
add_subdirectory(unit_test)
add_subdirectory(tools)
