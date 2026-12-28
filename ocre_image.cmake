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
# OPTIONS  Any other options of "ocre-image build", such as --version 1.0
# CMD      The arguments of the program, if "ocre run" gives none. This is the last one: everything after it is for the
#          program
#
# The image is a part of the default target. If the program is not, or has EXCLUDE_FROM_ALL, this builds it anyway.

set(OCRE_IMAGE_TOOL ${CMAKE_CURRENT_LIST_DIR}/tools/ocre-image)

function(ocre_image)
    # The program can have an argument with the name of one of ours
    set(options ${ARGV})
    set(arguments "")
    list(FIND options CMD position)
    if(NOT position EQUAL -1)
        list(SUBLIST options ${position} -1 arguments)
        list(REMOVE_AT arguments 0)
        list(SUBLIST options 0 ${position} options)
    endif()

    cmake_parse_arguments(IMAGE "" "TARGET;NAME;OUTPUT" "NEEDS;ENV;OPTIONS" ${options})

    if(NOT IMAGE_TARGET OR NOT IMAGE_NAME OR IMAGE_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "ocre_image() needs TARGET and NAME, and does not know '${IMAGE_UNPARSED_ARGUMENTS}'")
    endif()

    if(NOT IMAGE_OUTPUT)
        string(REGEX REPLACE "\\.wasm$" "" IMAGE_OUTPUT ${IMAGE_TARGET})
        string(APPEND IMAGE_OUTPUT .tar)
    endif()

    foreach(need ${IMAGE_NEEDS})
        list(APPEND IMAGE_OPTIONS --need ${need})
    endforeach()

    foreach(variable ${IMAGE_ENV})
        list(APPEND IMAGE_OPTIONS --env ${variable})
    endforeach()

    find_package(Python3 REQUIRED COMPONENTS Interpreter)

    cmake_path(ABSOLUTE_PATH IMAGE_OUTPUT BASE_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR} OUTPUT_VARIABLE output)

    add_custom_command(
        OUTPUT ${output}
        COMMAND ${Python3_EXECUTABLE} ${OCRE_IMAGE_TOOL} build --tag ${IMAGE_NAME} --output ${output} ${IMAGE_OPTIONS}
            $<TARGET_FILE:${IMAGE_TARGET}> ${arguments}
        DEPENDS ${IMAGE_TARGET} ${OCRE_IMAGE_TOOL}
        VERBATIM
    )

    get_filename_component(target ${output} NAME)
    add_custom_target(${target}-image ALL DEPENDS ${output})
endfunction()
