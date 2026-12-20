cmake_minimum_required(VERSION 3.25)
project(ferrite LANGUAGES C)
set(ECHO_BOARD "echo-mini" CACHE STRING "" FORCE)
set(ECHO_ENGINE_ONLY ON CACHE BOOL "")
set(ECHO_INTERFACE ferrite CACHE STRING "")
set(ECHO_RELEASE ON CACHE BOOL "")
set(ECHO_FIRMWARE_VERSION "0.1.0" CACHE STRING "" FORCE)
set(ECHO_BUILD_DEVICE ${CMAKE_CROSSCOMPILING} CACHE BOOL "")
if(CMAKE_CROSSCOMPILING)
    set(ECHO_BUILD_SIM OFF CACHE BOOL "")
    set(arch arm)
else()
    set(arch host)
endif()
add_subdirectory(.deps/echopod engine)
add_library(ferrite STATIC player/app.c player/display.c build/player-${arch}.o)
target_link_libraries(ferrite PUBLIC echo_engine echo_fonts PRIVATE echo_compact)
target_compile_options(ferrite PRIVATE -Wall -Wextra -Werror)
if(CMAKE_CROSSCOMPILING)
    target_compile_definitions(ferrite PRIVATE ECHO_STARTUP_SECTIONS)
    # Ferrite renders directly to strips; keep the required overlay header
    # without linking a scene VM and its separate theme renderer.
    set_property(TARGET echo_np_faces PROPERTY SOURCES ${CMAKE_CURRENT_SOURCE_DIR}/src/np_faces/entry.c)
    set(platform .deps/echopod/platform/device)
    get_directory_property(args DIRECTORY ${platform} DEFINITION ECHO_IMAGE_ARGUMENTS)
    get_directory_property(deps DIRECTORY ${platform} DEFINITION ECHO_IMAGE_DEPENDS)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    set(FERRITE_DATE "" CACHE STRING "Optional image header date YYYY-MM-DD")
    if(FERRITE_DATE)
        list(APPEND args --date ${FERRITE_DATE})
    endif()
    add_custom_target(ferrite_image
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/.deps/echopod/tools/make_image.py
            ${args} --brand Ferrite --build-tag FRT010 --output ${CMAKE_BINARY_DIR}/HIFIEC90.IMG
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/.deps/echopod/tools/size_report.py
            --build ${CMAKE_BINARY_DIR}/engine --summary --nm ${CMAKE_NM}
        DEPENDS ${deps} VERBATIM)
else()
    target_compile_definitions(echo_sim_storage PRIVATE _POSIX_C_SOURCE=200809L)
    target_compile_options(echo_sim PRIVATE -Wno-error=sign-conversion)
    target_link_libraries(echo_sim PRIVATE m)
    # Upstream cover builder narrows sizeof expressions on 64-bit GCC.
    target_compile_options(echo_library_scan PRIVATE -Wno-error=conversion)
endif()
