cmake_minimum_required(VERSION 3.20.0)

# The functions of the timers are called by a thread
set(OCRE_THREADS TRUE)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(timer)

add_executable(timer.wasm main.c)

target_link_libraries(timer.wasm
    PRIVATE
    ocre_timer
)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET timer.wasm NAME ${OCRE_TESTING}/timer:${OCRE_IMAGE_TAG}
    NEEDS
        "timer:/dev/timerfd=timerfd"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests the library ocre_timer"
)
