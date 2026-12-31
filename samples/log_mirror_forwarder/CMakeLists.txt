cmake_minimum_required(VERSION 3.20.0)

include(${CMAKE_CURRENT_LIST_DIR}/../../ocre.cmake)

add_subdirectory(../../ocre-sdk ocre-sdk)

project(log_mirror_forwarder)

set(CMAKE_BUILD_TYPE Release)

add_executable(log_mirror_forwarder.wasm
    main.c
    mongoose.c
)

target_compile_options(log_mirror_forwarder.wasm
    PRIVATE
    -Os -Wno-unknown-attributes
)
target_link_options(log_mirror_forwarder.wasm
    PRIVATE
    -z stack-size=8192
)

target_link_libraries(log_mirror_forwarder.wasm
    ocre_socket
)

# The one of Mongoose
set(OCRE_IMAGE_LICENSE GPL-2.0-only)

include(${CMAKE_CURRENT_LIST_DIR}/../../sample_images.cmake)

ocre_image(TARGET log_mirror_forwarder.wasm NAME ${OCRE_SAMPLES}/log_mirror_forwarder:${OCRE_IMAGE_TAG}
    NEEDS
        "network:/net=network,connect,listen,about=For the web page on port 8000 and for the MQTT server"
        "log:/log=directory,ro,about=The directory with the file syslog"
    OPTIONS ${OCRE_IMAGE_OPTIONS}
        --expose 8000
        --file /web=${CMAKE_CURRENT_LIST_DIR}/web
        --description "Shows a log file in a web page on port 8000 and sends new lines to an MQTT server"
)
