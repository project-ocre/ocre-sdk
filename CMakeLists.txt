cmake_minimum_required (VERSION 3.20.0)

project(ocre-sdk LANGUAGES NONE)

set(CMAKE_VERBOSE_MAKEFILE TRUE)

include(ExternalProject)
include(${CMAKE_CURRENT_LIST_DIR}/wasi_sdk.cmake)

make_directory(${CMAKE_CURRENT_BINARY_DIR}/dist)

# Each sample is a project of its own, because it is built for WebAssembly. The target has the name of the directory,
# and so has the image, unless there is a second argument.
function(ocre_sample directory)
    cmake_path(GET directory FILENAME name)
    set(image ${name})

    if(ARGN)
        set(image ${ARGN})
    endif()

    ExternalProject_Add(${name}
        SOURCE_DIR ${CMAKE_CURRENT_LIST_DIR}/${directory}
        CMAKE_ARGS "-DCMAKE_VERBOSE_MAKEFILE:BOOL=${CMAKE_VERBOSE_MAKEFILE}" "-DWASI_SDK_PATH:STRING=${WASI_SDK_PATH}"
        INSTALL_COMMAND cp ${image}.wasm ${CMAKE_CURRENT_BINARY_DIR}/dist
    )
endfunction()

ocre_sample(samples/blink)
ocre_sample(samples/button)
ocre_sample(samples/echo-server)
ocre_sample(samples/filesystem)
ocre_sample(samples/filesystem-full)
ocre_sample(samples/hello-world)
ocre_sample(samples/log_mirror_forwarder syslog_webserver)
ocre_sample(samples/messaging/multipublisher-subscriber/publisher_inside)
ocre_sample(samples/messaging/multipublisher-subscriber/publisher_outside)
ocre_sample(samples/messaging/multipublisher-subscriber/subscriber_temp)
ocre_sample(samples/modbus-client)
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
