cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(echo-server)

add_executable(echo-server.wasm src/main.c)

target_link_libraries(echo-server.wasm
    PUBLIC
    ocre_socket
)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET echo-server.wasm NAME ${OCRE_SAMPLES}/echo-server:${OCRE_IMAGE_TAG}
    NEEDS
        "network:/net=network,listen,about=To be a server on port 8000"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --expose 8000
        --description "A TCP server on port 8000 that sends back what it gets"
)
