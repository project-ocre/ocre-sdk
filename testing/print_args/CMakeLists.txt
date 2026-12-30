cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(print_args)

add_executable(print_args.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET print_args.wasm NAME ${OCRE_TESTING}/print_args:${OCRE_IMAGE_TAG}
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Prints its arguments and environment variables"
)
