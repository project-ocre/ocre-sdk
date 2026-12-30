cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../../ocre.cmake)

project(publisher)

add_executable(publisher.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../../sample_images.cmake)

# There is no need for /dev/tick. Ocre would add a timer that does not run, and the program would end at once.
ocre_image(TARGET publisher.wasm NAME ${OCRE_SAMPLES}/publisher:${OCRE_IMAGE_TAG}
    NEEDS
        "topic:/dev/topic=topic,wo,about=Where to send the messages"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Sends messages to a topic. Give it the timer /dev/tick with the option every"
)
