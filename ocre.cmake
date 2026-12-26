# The compiler for the containers, and the options that all the samples have. Include it before project().

include(${CMAKE_CURRENT_LIST_DIR}/wasi_sdk.cmake)

set(CMAKE_TOOLCHAIN_FILE ${WASI_SDK_PATH}/share/cmake/wasi-sdk.cmake)

set(CMAKE_EXE_LINKER_FLAGS "-Wl,--import-memory -Wl,--export-memory -Wl,--strip-all -Wl,--max-memory=4194304")
