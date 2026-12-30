cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(ocre_api_led)

add_executable(ocre_api_led.wasm main.c)

target_link_libraries(ocre_api_led.wasm
    PUBLIC
    ocre_api
)

# This is a test of the library, so it uses it on purpose
target_compile_definitions(ocre_api_led.wasm PRIVATE OCRE_API_NO_WARNING)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

# The LED is optional, because a file in /dev/gpio/led0/value is also enough, as on Linux
ocre_image(TARGET ocre_api_led.wasm NAME ${OCRE_TESTING}/ocre_api_led:${OCRE_IMAGE_TAG}
    NEEDS
        "led:/dev/gpio/led0=pin,out,optional,about=The LED. A file in /dev/gpio/led0/value is also enough"
        "timer:/dev/timerfd=timerfd"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests the pins of ocre_api.h"
)
