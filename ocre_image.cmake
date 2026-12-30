# Makes an OCI image from a program, with tools/ocre-image. ocre.cmake includes this file.
#
# ocre_image(TARGET target NAME name [OUTPUT file] [NEEDS need...] [ENV name=value...] [OPTIONS option...]
#            [CMD argument...])
#
# TARGET   The program, from add_executable()
# NAME     The name of the image, such as ghcr.io/user/hello:1.0
# OUTPUT   The file in the build directory. By default, the name of the target with .tar instead of .wasm
# NEEDS    What the container needs, such as "led:/dev/led=pin,out"
# ENV      Environment variables
# OPTIONS  Any other options of "ocre-image build", such as --version 1.0. A path begins in the source directory. They can
#          have generator expressions
# CMD      The arguments of the program, if "ocre run" gives none. This is the last one: everything after it is for the
#          program
#
# The image is a part of the default target. If the program is not, or has EXCLUDE_FROM_ALL, this builds it anyway. It is
# made again if the program or a file of the options changes.

set(OCRE_IMAGE_TOOL ${CMAKE_CURRENT_LIST_DIR}/tools/ocre-image)

# Add a value to the code of a command. Nothing between [==[ and ]==] has a meaning. If the value has the end in it, this
# takes more "=". The last "]" of the value can also be the beginning of the end.
function(ocre_image_add code value)
    set(equals "==")
    string(FIND "${value}]" "]${equals}]" position)
    while(NOT position EQUAL -1)
        string(APPEND equals "=")
        string(FIND "${value}]" "]${equals}]" position)
    endwhile()
    set(${code} "${${code}} [${equals}[\n${value}]${equals}]" PARENT_SCOPE)
endfunction()

function(ocre_image)
    # A list of CMake cannot have every text, for example one with a ";" or only one "[". So the options are not a list,
    # but the code of the command. After CMD, everything is for the program, also the name of one of ours.
    set(key "")
    set(options "")
    set(arguments "")
    # The caller can have variables with these names
    set(IMAGE_TARGET "")
    set(IMAGE_NAME "")
    set(IMAGE_OUTPUT "")
    math(EXPR last "${ARGC} - 1")
    foreach(i RANGE ${last})
        set(value "${ARGV${i}}")
        # Otherwise, a "$<" would begin a generator expression
        string(REPLACE "$<" "$<1:$><" literal "${value}")
        if(key STREQUAL "CMD")
            ocre_image_add(arguments "${literal}")
        elseif(value MATCHES "^(TARGET|NAME|OUTPUT|NEEDS|ENV|OPTIONS|CMD)$")
            set(key "${value}")
        elseif(key MATCHES "^(TARGET|NAME|OUTPUT)$" AND IMAGE_${key} STREQUAL "")
            set(IMAGE_${key} "${value}")
        elseif(key STREQUAL "NEEDS")
            string(APPEND options " --need")
            ocre_image_add(options "${literal}")
        elseif(key STREQUAL "ENV")
            string(APPEND options " --env")
            ocre_image_add(options "${literal}")
        elseif(key STREQUAL "OPTIONS")
            ocre_image_add(options "${value}")
        else()
            message(FATAL_ERROR "ocre_image() does not know '${value}'")
        endif()
    endforeach()

    # A name such as "off" is also one
    if(IMAGE_TARGET STREQUAL "" OR IMAGE_NAME STREQUAL "")
        message(FATAL_ERROR "ocre_image() needs TARGET and NAME")
    endif()

    if(IMAGE_OUTPUT STREQUAL "")
        string(REGEX REPLACE "\\.wasm$" "" IMAGE_OUTPUT "${IMAGE_TARGET}")
        string(APPEND IMAGE_OUTPUT .tar)
    endif()

    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    cmake_path(ABSOLUTE_PATH IMAGE_OUTPUT BASE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR} OUTPUT_VARIABLE output)

    # The depfile has the files that the options name, and the ones in their directories
    cmake_language(EVAL CODE "
        add_custom_command(
            OUTPUT \"\${output}\"
            COMMAND \"\${Python3_EXECUTABLE}\" \"\${OCRE_IMAGE_TOOL}\" build --tag \"\${IMAGE_NAME}\" --output \"\${output}\"
                --depfile \"\${output}.d\" ${options} -- \"$<TARGET_FILE:${IMAGE_TARGET}>\" ${arguments}
            DEPENDS \"\${IMAGE_TARGET}\" \"\${OCRE_IMAGE_TOOL}\"
            DEPFILE \"\${output}.d\"
            WORKING_DIRECTORY \"\${CMAKE_CURRENT_SOURCE_DIR}\"
            VERBATIM
        )
    ")

    # Make does not create it
    cmake_path(GET output PARENT_PATH directory)
    file(MAKE_DIRECTORY "${directory}")

    # The same name can be in several directories, and a target cannot have every character
    cmake_path(RELATIVE_PATH output BASE_DIRECTORY "${CMAKE_BINARY_DIR}" OUTPUT_VARIABLE path)
    string(REGEX REPLACE "[^A-Za-z0-9_.+-]" "_" target "${path}")
    if(NOT target STREQUAL path)
        string(MD5 hash "${path}")
        string(SUBSTRING "${hash}" 0 8 hash)
        string(APPEND target "-${hash}")
    endif()
    add_custom_target(${target}-image ALL DEPENDS "${output}")
endfunction()
