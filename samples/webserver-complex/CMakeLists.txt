cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(webserver-complex)

set(CMAKE_BUILD_TYPE Release)

add_executable(webserver-complex.wasm
    main.c
    mongoose.c
)

target_compile_options(webserver-complex.wasm
    PRIVATE
    -Os -Wno-unknown-attributes
    -D_WASI_EMULATED_PTHREAD
)
target_link_options(webserver-complex.wasm
    PRIVATE
    -z stack-size=8192
    -Wl,--initial-memory=65536  # Minimum size of linear memory
    -Wl,--max-memory=65536      # Maximum size of linear memory
)

target_link_libraries(webserver-complex.wasm
    ocre_socket
)

# The one of Mongoose
set(OCRE_IMAGE_LICENSE GPL-2.0-only)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET webserver-complex.wasm NAME ${OCRE_SAMPLES}/webserver-complex:${OCRE_IMAGE_TAG}
    NEEDS
        "network:/net=network,listen,about=To be a server on port 8000"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --expose 8000
        --description "A web server on port 8000 with several pages and a WebSocket and a small API"
)
