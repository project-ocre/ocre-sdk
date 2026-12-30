cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(timerfd)

add_executable(timerfd.wasm main.c)

target_link_libraries(timerfd.wasm
    PRIVATE
    ocre_timerfd
)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET timerfd.wasm NAME ${OCRE_TESTING}/timerfd:${OCRE_IMAGE_TAG}
    NEEDS
        "timer:/dev/timerfd=timerfd"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests the library ocre_timerfd"
)
