cmake_minimum_required (VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(filesystem-full)

set(CMAKE_BUILD_TYPE Release)

add_executable(filesystem-full.wasm main.c)

target_compile_options(filesystem-full.wasm
    PRIVATE
    -Os
    -Wno-unknown-attributes
)

target_link_options(filesystem-full.wasm
    PRIVATE
    -z stack-size=1024          # Probably larger than needed
    -Wl,--initial-memory=65536  # Minimum size of linear memory
    -Wl,--max-memory=65536      # Maximum size of linear memory
)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET filesystem-full.wasm NAME ${OCRE_SAMPLES}/filesystem-full:${OCRE_IMAGE_TAG}
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --capability filesystem
        --description "Uses most of the functions of the C library for files"
)
