cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(sleep5_return0)

add_executable(sleep5_return0.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET sleep5_return0.wasm NAME ${OCRE_TESTING}/sleep5_return0:${OCRE_IMAGE_TAG}
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Waits for five seconds and ends with the exit code 0"
)
