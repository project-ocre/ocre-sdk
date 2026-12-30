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

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

# The network is optional, because the library finds it in two places: /dev/network and /net
ocre_image(TARGET socket.wasm NAME ${OCRE_TESTING}/socket:${OCRE_IMAGE_TAG}
    NEEDS
        "network:/net=network,optional,about=The network. It can also be in /dev/network"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests the library ocre_socket"
)
