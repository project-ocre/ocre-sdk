cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(modbus-server)

set(CMAKE_BUILD_TYPE Release)

add_executable(modbus-server.wasm main.c mongoose.c)

target_compile_options(modbus-server.wasm
    PRIVATE
    -Os -Wno-unknown-attributes
)

target_link_options(modbus-server.wasm
    PRIVATE
    -z stack-size=16384
    -Wl,--initial-memory=65536  # Minimum size of linear memory
    -Wl,--max-memory=65536      # Maximum size of linear memory
)

target_link_libraries(modbus-server.wasm
    ocre_socket
)

# The one of Mongoose
set(OCRE_IMAGE_LICENSE GPL-2.0-only)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET modbus-server.wasm NAME ${OCRE_SAMPLES}/modbus-server:${OCRE_IMAGE_TAG}
    NEEDS
        "network:/net=network,listen,about=To be a server on port 1502"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --expose 1502
        --description "A Modbus TCP server on port 1502 with 64 registers"
)
