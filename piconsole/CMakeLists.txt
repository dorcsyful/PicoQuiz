cmake_minimum_required(VERSION 3.13)

# No project() call before this point: pico_sdk_import.cmake must set
# CMAKE_TOOLCHAIN_FILE (redirecting to arm-none-eabi-gcc) before CMake's
# *first* project() call in this file, even a language-less one, or the
# toolchain switch is silently ignored and the host compiler gets used.
option(TARGET_PICO "Build for RP2350 instead of Linux" OFF)
 
if(TARGET_PICO)
    include(cmake/pico_sdk_import.cmake)
    project(gameconsole C CXX ASM)
    pico_sdk_init()
else()
    project(gameconsole C)          # Linux build needs only a C compiler
endif()

add_subdirectory(engine/core)       # platform-independent, always built

if(TARGET_PICO)
    add_subdirectory(engine/platform/rp2350)
else()
    add_subdirectory(engine/platform/linux)
endif()