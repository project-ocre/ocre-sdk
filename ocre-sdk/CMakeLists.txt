cmake_minimum_required(VERSION 3.20.0)

project(ocre-sdk)

set(CMAKE_VERBOSE_MAKEFILE TRUE)

include(${CMAKE_CURRENT_LIST_DIR}/../network.cmake)

# The functions for the network, if they are there
if(OCRE_SOCKET_DIR)
    add_library(socket_wasi_ext STATIC ${OCRE_SOCKET_DIR}/src/wasi/wasi_socket_ext.c)
    target_include_directories(socket_wasi_ext PUBLIC ${OCRE_SOCKET_DIR}/inc)
endif()

# The functions of ocre_api.h, on top of virtual files
add_library(ocre_api STATIC ocre_api.c)
target_include_directories(ocre_api PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(ocre_api PRIVATE ocre_timerfd)

# The functions of sys/timerfd.h
add_library(ocre_timerfd STATIC timerfd.c)
target_include_directories(ocre_timerfd PUBLIC ${CMAKE_CURRENT_LIST_DIR}/include)
