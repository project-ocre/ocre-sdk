cmake_minimum_required (VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

project(ocre_api_timer)

add_executable(ocre_api_timer.wasm main.c)

add_subdirectory(../../ocre-sdk ocre-sdk)

target_link_libraries(ocre_api_timer.wasm
    PUBLIC
    ocre_api
)

# This is a test of the library, so it uses it on purpose
target_compile_definitions(ocre_api_timer.wasm PRIVATE OCRE_API_NO_WARNING)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET ocre_api_timer.wasm NAME ${OCRE_TESTING}/ocre_api_timer:${OCRE_IMAGE_TAG}
    NEEDS
        "timer:/dev/timerfd=timerfd"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests the timers of ocre_api.h"
)
