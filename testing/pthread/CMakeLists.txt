cmake_minimum_required(VERSION 3.20.0)

set(OCRE_THREADS TRUE)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(pthread)

add_executable(pthread.wasm main.c)
