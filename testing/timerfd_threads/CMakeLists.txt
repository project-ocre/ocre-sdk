cmake_minimum_required(VERSION 3.20.0)

# The same test as in ../timerfd, and more of it
set(OCRE_THREADS TRUE)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(timerfd_threads)

add_executable(timerfd_threads.wasm ../timerfd/main.c)

target_link_libraries(timerfd_threads.wasm
    PRIVATE
    ocre_timerfd
)

# The test starts another thread while the library is in fstat(), and has to know when this one waits for the lock
target_link_options(timerfd_threads.wasm PRIVATE -Wl,--wrap=fstat -Wl,--wrap=pthread_mutex_lock)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET timerfd_threads.wasm NAME ${OCRE_TESTING}/timerfd_threads:${OCRE_IMAGE_TAG}
    NEEDS
        "timer:/dev/timerfd=timerfd"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --description "Tests the library ocre_timerfd with threads"
)
