# Only for UDP. For TCP, use the library ocre_socket, which needs nothing from the runtime engine.
#
# The runtime engine of Ocre has functions for sockets, and these two files give them the usual names. They have to be from
# the same version as the runtime engine, so they are not in this repository:
#
# - WAMR_ROOT is the absolute path of the runtime engine, such as the submodule wasm-micro-runtime of ocre-runtime. It
#   can also be an environment variable.
# - Without it, they are in ocre-sdk/lib-socket. The archive of a release of Ocre has them there.
#
# This sets OCRE_SOCKET_DIR to the directory, or OCRE_NO_NETWORK to the reason if they are missing.
#
# The driver "net" of Ocre has UDP too. When ocre_socket uses it, this file can be removed.

if(NOT WAMR_ROOT AND DEFINED ENV{WAMR_ROOT})
    set(WAMR_ROOT $ENV{WAMR_ROOT})
endif()

if(WAMR_ROOT)
    set(OCRE_SOCKET_DIR ${WAMR_ROOT}/core/iwasm/libraries/lib-socket)
else()
    set(OCRE_SOCKET_DIR ${CMAKE_CURRENT_LIST_DIR}/ocre-sdk/lib-socket)
endif()

if(NOT EXISTS ${OCRE_SOCKET_DIR}/inc/wasi_socket_ext.h OR NOT EXISTS ${OCRE_SOCKET_DIR}/src/wasi/wasi_socket_ext.c)
    set(OCRE_NO_NETWORK "The functions for UDP are not in ${OCRE_SOCKET_DIR}. They belong to the runtime engine of Ocre. Set WAMR_ROOT to the absolute path of wasm-micro-runtime, which is a submodule of ocre-runtime.")
    unset(OCRE_SOCKET_DIR)
endif()

# For programs that cannot be built without them. Call it after ocre-sdk was added.
function(ocre_need_network)
    if(NOT TARGET socket_wasi_ext)
        include(${CMAKE_CURRENT_FUNCTION_LIST_DIR}/network.cmake)
        message(FATAL_ERROR "${PROJECT_NAME} needs socket_wasi_ext. ${OCRE_NO_NETWORK}")
    endif()
endfunction()
