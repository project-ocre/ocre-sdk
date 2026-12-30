cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(temperature-display)

add_executable(temperature-display.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET temperature-display.wasm NAME ${OCRE_SAMPLES}/temperature-display:${OCRE_IMAGE_TAG}
    NEEDS
        "temperature:/dev/temperature=topic,ro,about=The topic where temperature-sensor sends the temperature"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Shows the temperatures of temperature-sensor"
)
