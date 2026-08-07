add_library(core STATIC
    loop.c
    input.c
    draw.c
    glcdfont.c
    menu.c
)

target_include_directories(core PUBLIC
    ${CMAKE_SOURCE_DIR}          # so #include "abi.h" works
    ${CMAKE_CURRENT_SOURCE_DIR}  # so headers work with #include
)