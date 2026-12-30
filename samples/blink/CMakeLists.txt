cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(blink)

add_executable(blink.wasm main.c)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

# There is no need for /dev/led, because then a file in /dev/led/value would not be enough, which is how it works with a
# LED of the kernel of Linux. There is also none for /dev/tick: Ocre would add a timer that does not run, and the program
# would end at once.
ocre_image(TARGET blink.wasm NAME ${OCRE_SAMPLES}/blink:${OCRE_IMAGE_TAG}
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Blinks a LED. Give it the pin /dev/led and the timer /dev/tick with the option every"
)
