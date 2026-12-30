cmake_minimum_required(VERSION 3.20.0)

# The same test as in ../socket, and more of it
set(OCRE_THREADS TRUE)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(socket_threads)

add_executable(socket_threads.wasm ../socket/main.c)

target_link_libraries(socket_threads.wasm
    PRIVATE
    ocre_socket
)

# The test changes a socket while the library is in open()
target_link_options(socket_threads.wasm PRIVATE -Wl,--wrap=open)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

# The network is optional, because the library finds it in two places: /dev/network and /net
ocre_image(TARGET socket_threads.wasm NAME ${OCRE_TESTING}/socket_threads:${OCRE_IMAGE_TAG}
    NEEDS
        "network:/net=network,optional,about=The network. It can also be in /dev/network"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests the library ocre_socket with threads"
)
