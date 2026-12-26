cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(modbus-client)

ocre_need_network()

set(CMAKE_BUILD_TYPE Release)

add_executable(modbus-client.wasm main.c mongoose.c)

target_compile_options(modbus-client.wasm
    PRIVATE
    -Os -Wno-unknown-attributes
)

target_link_options(modbus-client.wasm
    PRIVATE
    -z stack-size=16384
    -Wl,--initial-memory=65536  # Minimum size of linear memory
    -Wl,--max-memory=65536      # Maximum size of linear memory
)

target_link_libraries(modbus-client.wasm
    socket_wasi_ext
)
