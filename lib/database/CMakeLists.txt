add_library(fuji_database STATIC
    fnDatabase.cpp
)

target_include_directories(fuji_database PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(fuji_database PUBLIC
    fuji_sqlite
)
