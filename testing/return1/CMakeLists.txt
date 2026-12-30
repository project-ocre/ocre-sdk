cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(return1)

add_executable(return1.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET return1.wasm NAME ${OCRE_TESTING}/return1:${OCRE_IMAGE_TAG}
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Ends with the exit code 1"
)
