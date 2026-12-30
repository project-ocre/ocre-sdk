cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../../ocre.cmake)

project(publisher)

add_executable(publisher.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../../sample_images.cmake)

ocre_image(TARGET publisher.wasm NAME ${OCRE_SAMPLES}/publisher:${OCRE_IMAGE_TAG}
    NEEDS
        "topic:/dev/topic=topic,wo,about=Where to send the messages"
        "tick:/dev/tick=timer,about=When to send one. Each second if it has no time"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Sends messages to a topic"
)
