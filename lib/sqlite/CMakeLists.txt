add_library(fuji_sqlite STATIC
    sqlite3.c
)

target_include_directories(fuji_sqlite PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
)

target_compile_definitions(fuji_sqlite PRIVATE
    SQLITE_THREADSAFE=1
    SQLITE_OMIT_LOAD_EXTENSION
    SQLITE_TEMP_STORE=3
    SQLITE_DQS=0
    SQLITE_DEFAULT_CACHE_SIZE=-128
)

find_package(Threads REQUIRED)

target_link_libraries(fuji_sqlite PUBLIC
    Threads::Threads
)

if(UNIX)
    target_link_libraries(fuji_sqlite PUBLIC m)
endif()
