cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(hello-world)

add_executable(hello-world.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET hello-world.wasm NAME ${OCRE_SAMPLES}/hello-world:${OCRE_IMAGE_TAG}
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Prints a banner and ends"
)
