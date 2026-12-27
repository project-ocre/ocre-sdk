cmake_minimum_required (VERSION 3.20.0)

project(ocre-sdk LANGUAGES NONE)

set(CMAKE_VERBOSE_MAKEFILE TRUE)

include(ExternalProject)
include(${CMAKE_CURRENT_LIST_DIR}/network.cmake)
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
        CMAKE_ARGS "-DCMAKE_VERBOSE_MAKEFILE:BOOL=${CMAKE_VERBOSE_MAKEFILE}" "-DWAMR_ROOT:STRING=${WAMR_ROOT}"
            "-DWASI_SDK_PATH:STRING=${WASI_SDK_PATH}"
        INSTALL_COMMAND cp ${image}.wasm ${CMAKE_CURRENT_BINARY_DIR}/dist
    )
endfunction()

ocre_sample(generic/big-sample)
ocre_sample(generic/blinky)
ocre_sample(generic/blinky-board-generic)
ocre_sample(generic/filesystem)
ocre_sample(generic/filesystem-full)
ocre_sample(generic/hello-world)
ocre_sample(generic/messaging/publisher)
ocre_sample(generic/messaging/subscriber)
ocre_sample(generic/messaging/multipublisher-subscriber/publisher_inside)
ocre_sample(generic/messaging/multipublisher-subscriber/publisher_outside)
ocre_sample(generic/messaging/multipublisher-subscriber/subscriber_temp)
ocre_sample(generic/shared-filesystem/shared-filesystem-reader)
ocre_sample(generic/shared-filesystem/shared-filesystem-writer)
ocre_sample(generic/virtual-files/blink)
ocre_sample(generic/virtual-files/button)
ocre_sample(generic/virtual-files/temperature-sensor)
ocre_sample(generic/virtual-files/temperature-display)

ocre_sample(board_specific/arduino_portenta_h7/blinky-h7)
ocre_sample(board_specific/b_u585i_iot02a/blinky-button)
ocre_sample(board_specific/b_u585i_iot02a/blinky-u585)
ocre_sample(board_specific/b_u585i_iot02a/blinky-xmas)

if(OCRE_NO_NETWORK)
    message(NOTICE "The samples with a network are not built: echo-server, log_mirror_forwarder, modbus-client, modbus-server, webserver and webserver-complex. ${OCRE_NO_NETWORK}")
else()
    ocre_sample(generic/echo-server)
    ocre_sample(generic/log_mirror_forwarder syslog_webserver)
    ocre_sample(generic/modbus-client)
    ocre_sample(generic/webserver)
    ocre_sample(generic/webserver-complex)
    ocre_sample(board_specific/b_u585i_iot02a/modbus-server)
endif()

# test images

ocre_sample(testing/cat)
ocre_sample(testing/ocre_api)
ocre_sample(testing/print_args)
ocre_sample(testing/pthread)
ocre_sample(testing/return0)
ocre_sample(testing/return1)
ocre_sample(testing/sleep5_return0)
ocre_sample(testing/timer)
ocre_sample(testing/timerfd)
