cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../../ocre.cmake)

project(subscriber)

add_executable(subscriber.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../../sample_images.cmake)

ocre_image(TARGET subscriber.wasm NAME ${OCRE_SAMPLES}/subscriber:${OCRE_IMAGE_TAG}
    NEEDS
        "bus:/dev/bus=topics,ro,about=All its messages are shown"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Shows the messages of all the topics"
)
