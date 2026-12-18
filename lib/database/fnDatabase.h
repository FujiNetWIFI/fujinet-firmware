#pragma once

#include <sqlite3.h>

class fnDatabase
{
public:
    fnDatabase() = default;
    ~fnDatabase();

    fnDatabase(const fnDatabase&) = delete;
    fnDatabase& operator=(const fnDatabase&) = delete;

    bool open(const char* path);
    void close();

    bool execute(const char* sql);

    const char* error() const;
    sqlite3* connection() const;

private:
    sqlite3* _db = nullptr;
};
