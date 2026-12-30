cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(socket)

add_executable(socket.wasm main.c)

target_link_libraries(socket.wasm
    PRIVATE
    ocre_socket
)

# The test changes a socket while the library is in open()
target_link_options(socket.wasm PRIVATE -Wl,--wrap=open)
