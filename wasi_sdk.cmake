# Finds the WASI SDK, and sets WASI_SDK_PATH to its directory. The first one of these is used:
#
# - WASI_SDK_PATH, a variable of CMake or of the environment
# - /opt/wasi-sdk
# - This version, which is downloaded once to the directory .wasi-sdk of this repository

set(WASI_SDK_VERSION 29)

# A relative path starts in the directory where the command runs, but the samples are built in other directories. For a
# variable of the command line, CMake makes it absolute here, because of the type PATH
if(DEFINED CACHE{WASI_SDK_PATH})
    set(WASI_SDK_PATH "${WASI_SDK_PATH}" CACHE PATH "Directory of the WASI SDK")
endif()

function(use_wasi_sdk_of_environment)
    # When the build configures again, the current directory is another one. So keep what was found the first time.
    if("$ENV{WASI_SDK_PATH}" STREQUAL "${OCRE_WASI_SDK_NAME}" AND EXISTS "${OCRE_WASI_SDK}/share/cmake/wasi-sdk.cmake")
        set(WASI_SDK_PATH ${OCRE_WASI_SDK} PARENT_SCOPE)
        return()
    endif()

    # PWD is the directory of the shell. Another program can start CMake in a directory of its own, and then only the real
    # one is right. But a build can also start it for a part of the build, in the directory of this part.
    execute_process(COMMAND pwd OUTPUT_VARIABLE current OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    get_filename_component(path "$ENV{WASI_SDK_PATH}" ABSOLUTE BASE_DIR "${current}")

    if(NOT EXISTS ${path}/share/cmake/wasi-sdk.cmake)
        get_filename_component(path "$ENV{WASI_SDK_PATH}" ABSOLUTE BASE_DIR "$ENV{PWD}")
    endif()

    set(OCRE_WASI_SDK_NAME "$ENV{WASI_SDK_PATH}" CACHE INTERNAL "The value of WASI_SDK_PATH in the environment")
    set(OCRE_WASI_SDK ${path} CACHE INTERNAL "The directory that was found for this value")
    set(WASI_SDK_PATH ${path} PARENT_SCOPE)
endfunction()

if(NOT WASI_SDK_PATH AND NOT "$ENV{WASI_SDK_PATH}" STREQUAL "")
    use_wasi_sdk_of_environment()
endif()

if(NOT WASI_SDK_PATH AND EXISTS /opt/wasi-sdk/share/cmake/wasi-sdk.cmake)
    set(WASI_SDK_PATH /opt/wasi-sdk)
endif()

function(download_wasi_sdk)
    # The checksums of the release at github.com/WebAssembly/wasi-sdk. Change them together with the version, which is also
    # in samples/hello-world/Containerfile.
    set(SHA256_x86_64-linux 87d1d1a2879d139cdc624b968efad3d4a97b8078cdff95e63ac88ecafd1a0171)
    set(SHA256_arm64-linux 052ad773397dc9e5aa99fb4cfef694175e6b1e81bb2ad1d3c8e7b3fc81441b7c)
    set(SHA256_x86_64-macos d0de2fd3ea5c57060efa87e4356c164bec3689972f2386f0c9a89c58e10cec8d)
    set(SHA256_arm64-macos e11552913e3f99e834d7fe7da1bd081abaf764759ed76b6097a34c63fc83665e)

    # CMake only knows the host after project(), but the compiler is needed before
    execute_process(COMMAND uname -sm OUTPUT_VARIABLE host OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    string(REGEX REPLACE "^Linux (.*)$" "\\1-linux" host "${host}")
    string(REGEX REPLACE "^Darwin (.*)$" "\\1-macos" host "${host}")
    string(REPLACE aarch64 arm64 host "${host}")

    if(NOT DEFINED SHA256_${host})
        message(FATAL_ERROR "There is no WASI SDK in /opt/wasi-sdk, and none to download for this computer. Set WASI_SDK_PATH to its directory.")
    endif()

    set(name wasi-sdk-${WASI_SDK_VERSION}.0-${host})
    set(directory ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.wasi-sdk)

    if(NOT EXISTS ${directory}/${name}/share/cmake/wasi-sdk.cmake)
        # Several samples can be built at the same time
        file(MAKE_DIRECTORY ${directory})
        file(LOCK ${directory}/lock GUARD FUNCTION)
    endif()

    if(NOT EXISTS ${directory}/${name}/share/cmake/wasi-sdk.cmake)
        message(STATUS "Downloading the WASI SDK ${WASI_SDK_VERSION} to ${directory}")
        file(DOWNLOAD
            https://github.com/WebAssembly/wasi-sdk/releases/download/wasi-sdk-${WASI_SDK_VERSION}/${name}.tar.gz
            ${directory}/${name}.tar.gz
            STATUS status
            TLS_VERIFY ON
        )

        # With EXPECTED_HASH, CMake reports an error, but continues
        list(GET status 0 code)
        file(SHA256 ${directory}/${name}.tar.gz checksum)

        if(code OR NOT checksum STREQUAL SHA256_${host})
            file(REMOVE ${directory}/${name}.tar.gz)
            message(FATAL_ERROR "Failed to download the WASI SDK (${status}), or its checksum is wrong. Set WASI_SDK_PATH to the directory of another one.")
        endif()

        # Only a complete one gets the final name
        file(REMOVE_RECURSE ${directory}/new ${directory}/${name})
        file(ARCHIVE_EXTRACT INPUT ${directory}/${name}.tar.gz DESTINATION ${directory}/new)
        file(RENAME ${directory}/new/${name} ${directory}/${name})
        file(REMOVE_RECURSE ${directory}/new ${directory}/${name}.tar.gz)
    endif()

    set(WASI_SDK_PATH ${directory}/${name} PARENT_SCOPE)
endfunction()

if(NOT WASI_SDK_PATH)
    download_wasi_sdk()
elseif(NOT EXISTS ${WASI_SDK_PATH}/share/cmake/wasi-sdk.cmake)
    message(FATAL_ERROR "There is no WASI SDK in ${WASI_SDK_PATH}")
endif()

message(STATUS "Using the WASI SDK in ${WASI_SDK_PATH}")
