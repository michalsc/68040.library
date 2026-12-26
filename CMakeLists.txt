cmake_minimum_required(VERSION 3.14.0)
project(68040 VERSION 2.1.0)

include(cmake/bin2h.cmake)
include(cmake/verstring.cmake)
get_verstring(VERSTRING)

if(NOT TARGET devicetree)
    add_subdirectory(devicetree.resource EXCLUDE_FROM_ALL)
endif()

add_executable(68040.library
    src/main.c
    src/init.c
    src/cachepredma.c
    src/cachepostdma.c
)

bin_to_header(68040.library)

target_compile_options(68040.library PRIVATE -Os -m68040 -msmall-code -mregparm=4 -fomit-frame-pointer)
target_compile_definitions(68040.library PRIVATE  VERSION_STRING="${VERSTRING}")
target_include_directories(68040.library PRIVATE include)
target_link_options(68040.library PRIVATE -ffreestanding -nostdlib -nostartfiles -s -Wl,-e_rom_start -Wl,-T${CMAKE_CURRENT_SOURCE_DIR}/ldscript.lds)
target_link_libraries(68040.library devicetree)

set_target_properties(68040.library PROPERTIES LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/ldscript.lds)

install(FILES ${CMAKE_BINARY_DIR}/68040.library.h DESTINATION .)
