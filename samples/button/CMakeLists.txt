cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(button)

add_executable(button.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET button.wasm NAME ${OCRE_SAMPLES}/button:${OCRE_IMAGE_TAG}
    NEEDS
        "button:/dev/button=pin,edge,about=The button. Use edge=rising"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Counts how many times a button was pressed"
)
