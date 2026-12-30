cmake_minimum_required (VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(filesystem)

add_executable(filesystem.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET filesystem.wasm NAME ${OCRE_SAMPLES}/filesystem:${OCRE_IMAGE_TAG}
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --capability filesystem
        --description "Creates a directory and a file and reads them again"
)
