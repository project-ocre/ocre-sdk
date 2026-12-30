cmake_minimum_required (VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(ocre_api_publisher)

add_executable(ocre_api_publisher.wasm main.c)

target_link_libraries(ocre_api_publisher.wasm
    PUBLIC
    ocre_api
)

# This is a test of the library, so it uses it on purpose
target_compile_definitions(ocre_api_publisher.wasm PRIVATE OCRE_API_NO_WARNING)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

# The topic is optional, because the program also works with all of /dev/bus
ocre_image(TARGET ocre_api_publisher.wasm NAME ${OCRE_TESTING}/ocre_api_publisher:${OCRE_IMAGE_TAG}
    NEEDS
        "topic:/dev/bus/test.topic=topic,wo,optional,about=Where to send the messages. All of /dev/bus is also enough"
        "timer:/dev/timerfd=timerfd"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests how ocre_api.h sends messages"
)
