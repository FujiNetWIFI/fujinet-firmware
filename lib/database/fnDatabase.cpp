#include "fnDatabase.h"
#include <cstdio>

fnDatabase::~fnDatabase()
{
    close();
}

bool fnDatabase::open(const char* path)
{
    close();

    if (_db != nullptr)
        return false;

    int rc = sqlite3_open_v2(
        path,
        &_db,
        SQLITE_OPEN_READWRITE |
        SQLITE_OPEN_CREATE,
        nullptr
    );

    if (rc != SQLITE_OK)
    {
        printf("SQLite open error: %s\n", error());
        close();
        return false;
    }

    sqlite3_busy_timeout(_db, 1000);

    return true;
}

void fnDatabase::close()
{
    if (_db != nullptr)
    {
        if (sqlite3_close(_db) == SQLITE_OK)
            _db = nullptr;
    }
}

bool fnDatabase::execute(const char* sql)
{
    if (_db == nullptr)
        return false;

    char* error_message = nullptr;

    int rc = sqlite3_exec(
        _db,
        sql,
        nullptr,
        nullptr,
        &error_message
    );

    if (rc != SQLITE_OK)
    {
        printf(
            "SQLite error: %s\n",
            error_message ? error_message : error()
        );

        sqlite3_free(error_message);
        return false;
    }

    return true;
}

const char* fnDatabase::error() const
{
    return _db
        ? sqlite3_errmsg(_db)
        : "Database not open";
}

sqlite3* fnDatabase::connection() const
{
    return _db;
}
