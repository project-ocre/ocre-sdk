cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(temperature-sensor)

add_executable(temperature-sensor.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

# There is no need for /dev/tick. Ocre would add a timer that does not run, and the program would end at once.
ocre_image(TARGET temperature-sensor.wasm NAME ${OCRE_SAMPLES}/temperature-sensor:${OCRE_IMAGE_TAG}
    NEEDS
        "temperature:/dev/temperature=topic,wo,about=Where to send the temperature"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Sends a temperature to a topic. Give it the timer /dev/tick with the option every"
)
