cmake_minimum_required (VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../../ocre.cmake)

add_subdirectory(../../../ocre-sdk ocre-sdk)

project(shared-filesystem-writer)

add_executable(shared-filesystem-writer.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../../sample_images.cmake)

ocre_image(TARGET shared-filesystem-writer.wasm NAME ${OCRE_SAMPLES}/shared-filesystem-writer:${OCRE_IMAGE_TAG}
    NEEDS
        "shared:/shared=directory,about=A volume or directory for both containers"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --volume /shared
        --description "Writes a file for shared-filesystem-reader"
)
