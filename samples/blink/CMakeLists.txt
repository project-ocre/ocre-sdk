cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(blink)

add_executable(blink.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

# The LED is optional, because a file in /dev/led/value is also enough. This is how it works with a LED of the kernel of
# Linux.
ocre_image(TARGET blink.wasm NAME ${OCRE_SAMPLES}/blink:${OCRE_IMAGE_TAG}
    NEEDS
        "led:/dev/led=pin,out,optional,about=The LED. A file in /dev/led/value is also enough"
        "tick:/dev/tick=timer,about=When the LED changes. Each second if it has no time"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Blinks a LED"
)
