# The compiler for the containers, and the options that all the samples have. Include it before project(). If the program
# has threads, set OCRE_THREADS before.

include(${CMAKE_CURRENT_LIST_DIR}/wasi_sdk.cmake)
include(${CMAKE_CURRENT_LIST_DIR}/ocre_image.cmake)

if(OCRE_THREADS)
    set(CMAKE_TOOLCHAIN_FILE ${WASI_SDK_PATH}/share/cmake/wasi-sdk-pthread.cmake)
else()
    set(CMAKE_TOOLCHAIN_FILE ${WASI_SDK_PATH}/share/cmake/wasi-sdk.cmake)
endif()

# With the stack at the beginning of the memory, a program stops if its stack is too small. Otherwise, it would write over
# its own variables
set(CMAKE_EXE_LINKER_FLAGS "-Wl,--strip-all -Wl,--stack-first -Wl,--max-memory=4194304")
