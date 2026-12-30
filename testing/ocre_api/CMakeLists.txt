cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(ocre_api)

add_executable(ocre_api.wasm main.c)

target_link_libraries(ocre_api.wasm
    PRIVATE
    ocre_api
)

# This is a test of the library, so it uses it on purpose
target_compile_definitions(ocre_api.wasm PRIVATE OCRE_API_NO_WARNING)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

# This test has files and a topic instead of the pins
ocre_image(TARGET ocre_api.wasm NAME ${OCRE_TESTING}/ocre_api:${OCRE_IMAGE_TAG}
    NEEDS
        "timer:/dev/timerfd=timerfd"
        "bus:/dev/bus=topics"
        "led:/dev/gpio/led0/value=file"
        "button:/dev/gpio/2/13/value=file,ro"
        "press:/dev/gpio/2/13/edge=topic,ro"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests the library ocre_api"
)
