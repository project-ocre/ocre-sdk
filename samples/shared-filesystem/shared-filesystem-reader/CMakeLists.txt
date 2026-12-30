cmake_minimum_required (VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../../ocre.cmake)

add_subdirectory(../../../ocre-sdk ocre-sdk)

project(shared-filesystem-reader)

add_executable(shared-filesystem-reader.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../../sample_images.cmake)

ocre_image(TARGET shared-filesystem-reader.wasm NAME ${OCRE_SAMPLES}/shared-filesystem-reader:${OCRE_IMAGE_TAG}
    NEEDS
        "shared:/shared=directory,ro,about=The same volume or directory as for shared-filesystem-writer"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Reads the file of shared-filesystem-writer"
)
