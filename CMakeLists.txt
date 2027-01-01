cmake_minimum_required (VERSION 3.20.0)

project(ocre-sdk LANGUAGES NONE)

set(CMAKE_VERBOSE_MAKEFILE TRUE)

include(ExternalProject)
include(${CMAKE_CURRENT_LIST_DIR}/wasi_sdk.cmake)

include(${CMAKE_CURRENT_LIST_DIR}/sample_images.cmake)

# The programs are in dist, where the build of Ocre looks for them, and the images are in images
make_directory(${CMAKE_CURRENT_BINARY_DIR}/dist)
make_directory(${CMAKE_CURRENT_BINARY_DIR}/images)

# Each sample is a project of its own, because it is built for WebAssembly. The target, the program and the image have the
# name of the directory.
function(ocre_sample directory)
    cmake_path(GET directory FILENAME name)

    # CMake does not know when a file of the other project changes, so this one always has to look
    ExternalProject_Add(${name}
        SOURCE_DIR ${CMAKE_CURRENT_LIST_DIR}/${directory}
        CMAKE_ARGS
            "-DCMAKE_VERBOSE_MAKEFILE:BOOL=${CMAKE_VERBOSE_MAKEFILE}"
            "-DWASI_SDK_PATH:STRING=${WASI_SDK_PATH}"
            "-DOCRE_IMAGE_TAG:STRING=${OCRE_IMAGE_TAG}"
            "-DOCRE_IMAGE_REVISION:STRING=${OCRE_IMAGE_REVISION}"
        BUILD_ALWAYS TRUE
        INSTALL_COMMAND ${CMAKE_COMMAND} -E copy ${name}.wasm ${CMAKE_CURRENT_BINARY_DIR}/dist
        COMMAND ${CMAKE_COMMAND} -E copy ${name}.tar ${CMAKE_CURRENT_BINARY_DIR}/images
    )
endfunction()

ocre_sample(samples/blink)
ocre_sample(samples/button)
ocre_sample(samples/echo-server)
ocre_sample(samples/filesystem)
ocre_sample(samples/filesystem-full)
ocre_sample(samples/hello-world)
ocre_sample(samples/log_mirror_forwarder)
ocre_sample(samples/messaging/publisher)
ocre_sample(samples/messaging/subscriber)
ocre_sample(samples/modbus-server)
ocre_sample(samples/shared-filesystem/shared-filesystem-reader)
ocre_sample(samples/shared-filesystem/shared-filesystem-writer)
ocre_sample(samples/temperature-display)
ocre_sample(samples/temperature-sensor)
ocre_sample(samples/webserver)
ocre_sample(samples/webserver-complex)

# Programs for tests, and the old samples of ocre_api.h

ocre_sample(testing/big-sample)
ocre_sample(testing/cat)
ocre_sample(testing/ocre_api)
ocre_sample(testing/ocre_api_led)
ocre_sample(testing/ocre_api_publisher)
ocre_sample(testing/ocre_api_subscriber)
ocre_sample(testing/ocre_api_timer)
ocre_sample(testing/print_args)
ocre_sample(testing/pthread)
ocre_sample(testing/return0)
ocre_sample(testing/return1)
ocre_sample(testing/sleep5_return0)
ocre_sample(testing/socket)
ocre_sample(testing/socket_threads)
ocre_sample(testing/timer)
ocre_sample(testing/timerfd)
ocre_sample(testing/timerfd_threads)
