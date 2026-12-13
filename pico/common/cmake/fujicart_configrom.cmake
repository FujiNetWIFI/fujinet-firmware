# fujicart_configrom(<target> [ROM <file>] [CHECKS <arg>...]) -- make <target>'s fujiconfigrom.h
# in the build tree with tools/mkromh.py, from FUJI_CONFIG_ROM (build-cart.sh's fresh client)
# if set, else from ROM, a name in pico/roms/ or an absolute path. CHECKS are mkromh.py's.

get_filename_component(FUJICART_ROMS ${CMAKE_CURRENT_LIST_DIR}/../../roms ABSOLUTE)
set(FUJICART_MKROMH ${CMAKE_CURRENT_LIST_DIR}/../tools/mkromh.py)

function(fujicart_configrom target)
    find_package(Python3 REQUIRED COMPONENTS Interpreter)
    cmake_parse_arguments(ARG "" "ROM" "CHECKS" ${ARGN})
    if(FUJI_CONFIG_ROM)
        set(rom ${FUJI_CONFIG_ROM})
    elseif(ARG_ROM)
        set(rom ${ARG_ROM})
        if(NOT IS_ABSOLUTE ${rom})
            set(rom ${FUJICART_ROMS}/${rom})
        endif()
    else()
        message(FATAL_ERROR "${target}: no CONFIG ROM; pass -DFUJI_CONFIG_ROM=<client>")
    endif()

    set(dir ${CMAKE_CURRENT_BINARY_DIR}/configrom)
    add_custom_command(OUTPUT ${dir}/fujiconfigrom.h
        COMMAND ${Python3_EXECUTABLE} ${FUJICART_MKROMH} ${ARG_CHECKS}
                -o ${dir}/fujiconfigrom.h ${rom}
        DEPENDS ${rom} ${FUJICART_MKROMH}
        COMMENT "fujiconfigrom.h from ${rom}"
        VERBATIM)
    target_sources(${target} PRIVATE ${dir}/fujiconfigrom.h)
    # ahead of FUJI_GEN, where an older build-cart.sh left its own
    target_include_directories(${target} BEFORE PRIVATE ${dir})
endfunction()
