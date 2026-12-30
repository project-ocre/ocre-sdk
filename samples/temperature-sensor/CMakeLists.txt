cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(temperature-sensor)

add_executable(temperature-sensor.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET temperature-sensor.wasm NAME ${OCRE_SAMPLES}/temperature-sensor:${OCRE_IMAGE_TAG}
    NEEDS
        "temperature:/dev/temperature=topic,wo,about=Where to send the temperature"
        "tick:/dev/tick=timer,about=When to send it. Each second if it has no time"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Sends a temperature to a topic"
)
