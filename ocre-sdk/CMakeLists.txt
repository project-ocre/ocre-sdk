cmake_minimum_required(VERSION 3.20.0)

project(ocre-sdk)

set(CMAKE_VERBOSE_MAKEFILE TRUE)

include(${CMAKE_CURRENT_LIST_DIR}/../network.cmake)

# The functions of the runtime engine for sockets, if they are there. Only UDP needs them.
if(OCRE_SOCKET_DIR)
    add_library(socket_wasi_ext STATIC ${OCRE_SOCKET_DIR}/src/wasi/wasi_socket_ext.c)
    target_include_directories(socket_wasi_ext PUBLIC ${OCRE_SOCKET_DIR}/inc)
endif()

# The functions of ocre_api.h, on top of virtual files. The warning of the header is for who uses it, and not for us.
add_library(ocre_api STATIC ocre_api.c)
target_compile_definitions(ocre_api PRIVATE OCRE_API_NO_WARNING)
target_include_directories(ocre_api PUBLIC ${CMAKE_CURRENT_LIST_DIR})
target_link_libraries(ocre_api PRIVATE ocre_timerfd)

# The functions of sys/timerfd.h
add_library(ocre_timerfd STATIC timerfd.c)
target_include_directories(ocre_timerfd PUBLIC ${CMAKE_CURRENT_LIST_DIR}/include)

# The POSIX timers, such as timer_create(). It has its own time.h and signal.h, which include the ones of the C library.
add_library(ocre_timer STATIC timer.c)
target_include_directories(ocre_timer PUBLIC ${CMAKE_CURRENT_LIST_DIR}/include-timer)
target_compile_definitions(ocre_timer PUBLIC _WASI_EMULATED_SIGNAL)
target_link_libraries(ocre_timer PRIVATE ocre_timerfd)

# TCP sockets, on top of the driver net. It has its own headers for what the C library does not have.
add_library(ocre_socket STATIC socket.c netdb.c)
target_include_directories(ocre_socket PUBLIC ${CMAKE_CURRENT_LIST_DIR}/include-socket)
target_compile_options(ocre_socket PRIVATE -Os)
