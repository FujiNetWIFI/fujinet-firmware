# fujicart_configrom(<target> [ROM <file>] [CHECKS <arg>...]) -- make <target>'s fujiconfigrom.h
# in the build tree with tools/mkromh.py, from FUJI_CONFIG_ROM (build-cart.sh's fresh client)
# if set, else from ROM, a name in pico/roms/ or an absolute path. CHECKS are mkromh.py's.

include(${CMAKE_CURRENT_LIST_DIR}/fujicart_rom.cmake)

function(fujicart_configrom target)
    cmake_parse_arguments(ARG "" "ROM" "CHECKS" ${ARGN})
    if(FUJI_CONFIG_ROM)
        get_filename_component(rom ${FUJI_CONFIG_ROM} ABSOLUTE)
    elseif(ARG_ROM)
        set(rom ${ARG_ROM})
    else()
        message(FATAL_ERROR "${target}: no CONFIG ROM; pass -DFUJI_CONFIG_ROM=<client>")
    endif()
    fujicart_rom(${target} ROM ${rom} HEADER fujiconfigrom.h DIR configrom ARGS ${ARG_CHECKS})
endfunction()
