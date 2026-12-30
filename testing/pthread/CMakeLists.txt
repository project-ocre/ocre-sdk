cmake_minimum_required(VERSION 3.20.0)

set(OCRE_THREADS TRUE)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(pthread)

add_executable(pthread.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET pthread.wasm NAME ${OCRE_TESTING}/pthread:${OCRE_IMAGE_TAG}
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Starts four threads that print for ten seconds"
)
