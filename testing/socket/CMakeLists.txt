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

# There is no need for the network, because the library finds it in two places: /dev/network and /net
ocre_image(TARGET socket.wasm NAME ${OCRE_TESTING}/socket:${OCRE_IMAGE_TAG}
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests the library ocre_socket. Give it the capability networking"
)
