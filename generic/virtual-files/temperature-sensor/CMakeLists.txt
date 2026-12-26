cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../../ocre.cmake)

project(temperature-sensor)

add_executable(temperature-sensor.wasm main.c)
