cmake_minimum_required (VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(ocre_api_subscriber)

add_executable(ocre_api_subscriber.wasm main.c)

target_link_libraries(ocre_api_subscriber.wasm
    PUBLIC
    ocre_api
)

# This is a test of the library, so it uses it on purpose
target_compile_definitions(ocre_api_subscriber.wasm PRIVATE OCRE_API_NO_WARNING)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET ocre_api_subscriber.wasm NAME ${OCRE_TESTING}/ocre_api_subscriber:${OCRE_IMAGE_TAG}
    NEEDS
        "bus:/dev/bus=topics,ro,about=It shows the messages of topics that begin with test."
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests how ocre_api.h gets messages"
)
