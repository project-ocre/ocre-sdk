cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(big-sample)

add_executable(big-sample.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET big-sample.wasm NAME ${OCRE_TESTING}/big-sample:${OCRE_IMAGE_TAG}
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "A large program that prints about 1 MB"
)
