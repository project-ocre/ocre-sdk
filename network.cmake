# WASI has no functions to open a connection. The runtime engine of Ocre adds them, with these two files, which have to
# be from the same version. So they are not in this repository:
#
# - WAMR_ROOT is the absolute path of the runtime engine, such as the submodule wasm-micro-runtime of ocre-runtime. It
#   can also be an environment variable.
# - Without it, they are in ocre-sdk/lib-socket. The archive of a release of Ocre has them there.
#
# This sets OCRE_SOCKET_DIR to the directory, or OCRE_NO_NETWORK to the reason if they are missing.
#
# Later, a library for socket() on top of the virtual files of the driver "net" replaces them. Then the container does
# not need anything from the runtime engine, and this file can be removed.

if(NOT WAMR_ROOT AND DEFINED ENV{WAMR_ROOT})
    set(WAMR_ROOT $ENV{WAMR_ROOT})
endif()

if(WAMR_ROOT)
    set(OCRE_SOCKET_DIR ${WAMR_ROOT}/core/iwasm/libraries/lib-socket)
else()
    set(OCRE_SOCKET_DIR ${CMAKE_CURRENT_LIST_DIR}/ocre-sdk/lib-socket)
endif()

if(NOT EXISTS ${OCRE_SOCKET_DIR}/inc/wasi_socket_ext.h OR NOT EXISTS ${OCRE_SOCKET_DIR}/src/wasi/wasi_socket_ext.c)
    set(OCRE_NO_NETWORK "The functions for the network are not in ${OCRE_SOCKET_DIR}. They belong to the runtime engine of Ocre. Set WAMR_ROOT to the absolute path of wasm-micro-runtime, which is a submodule of ocre-runtime.")
    unset(OCRE_SOCKET_DIR)
endif()

# For the samples that cannot be built without them. Call it after ocre-sdk was added.
function(ocre_need_network)
    if(NOT TARGET socket_wasi_ext)
        include(${CMAKE_CURRENT_FUNCTION_LIST_DIR}/network.cmake)
        message(FATAL_ERROR "${PROJECT_NAME} needs the network. ${OCRE_NO_NETWORK}")
    endif()
endfunction()
