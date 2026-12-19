# fujicart_rom(<target> ROM <file> HEADER <name.h> [DIR <dir>] [ARGS <arg>...]) -- make <target>'s
# <name.h> in the build tree's <dir> (default roms) with tools/mkromh.py and ARGS, from ROM, a name
# in pico/roms/ or an absolute path.

get_filename_component(FUJICART_ROMS ${CMAKE_CURRENT_LIST_DIR}/../../roms ABSOLUTE)
set(FUJICART_MKROMH ${CMAKE_CURRENT_LIST_DIR}/../tools/mkromh.py)

function(fujicart_rom target)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    cmake_parse_arguments(ARG "" "ROM;HEADER;DIR" "ARGS" ${ARGN})
    set(rom ${ARG_ROM})
    if(NOT IS_ABSOLUTE ${rom})
        set(rom ${FUJICART_ROMS}/${rom})
    endif()
    if(NOT ARG_DIR)
        set(ARG_DIR roms)
    endif()

    set(dir ${CMAKE_CURRENT_BINARY_DIR}/${ARG_DIR})
    add_custom_command(OUTPUT ${dir}/${ARG_HEADER}
        COMMAND ${Python3_EXECUTABLE} ${FUJICART_MKROMH} ${ARG_ARGS}
                -o ${dir}/${ARG_HEADER} ${rom}
        DEPENDS ${rom} ${FUJICART_MKROMH}
        COMMENT "${ARG_HEADER} from ${rom}"
        VERBATIM)
    target_sources(${target} PRIVATE ${dir}/${ARG_HEADER})
    # ahead of FUJI_GEN, where an older build-cart.sh left its own
    target_include_directories(${target} BEFORE PRIVATE ${dir})
endfunction()
