find_package(SDL2 REQUIRED)

add_executable(host
    main.c
    loader.c            # dlopen implementation of loader.h
)

target_link_libraries(host PRIVATE
    core
    SDL2::SDL2
    ${CMAKE_DL_LIBS}    # -ldl for dlopen, portably
)
target_include_directories(host PRIVATE ${SDL2_INCLUDE_DIRS})