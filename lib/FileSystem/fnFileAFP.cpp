#include "fnFileAFP.h"

#include <cstring>

success_is_true FileHandlerAFP::open(const std::string &path, const char *mode)
{
    if (mode == nullptr)
        RETURN_ERROR_AS_FALSE();

    const bool read_and_write = strchr(mode, '+') != nullptr;
    AFPOpenMode first;

    switch (mode[0])
    {
    case 'r':
        first = read_and_write ? AFPOpenMode::Update : AFPOpenMode::Read;
        break;
    case 'w':
        first = AFPOpenMode::Write;
        break;
    case 'a':
        first = AFPOpenMode::Append;
        break;
    default:
        RETURN_ERROR_AS_FALSE();
    }

    if (_file.open(path, first).is_error())
        RETURN_ERROR_AS_FALSE();

    // Write and Append are write-only, so "w+" and "a+" make or empty the
    // file that way and then reopen it for both.
    if (read_and_write && first != AFPOpenMode::Update)
    {
        const uint64_t start = _file.tell();
        if (_file.close().is_error() || _file.open(path, AFPOpenMode::Update).is_error())
            RETURN_ERROR_AS_FALSE();
        _file.seek(start);
    }

    RETURN_SUCCESS_AS_TRUE();
}

int FileHandlerAFP::close(bool destroy)
{
    const int result = _file.close().is_success() ? 0 : -1;
    if (destroy)
        delete this;
    return result;
}

int FileHandlerAFP::seek(long int off, int whence)
{
    long target;
    if (seek_target(off, whence, tell(), static_cast<long>(_file.size()), &target).is_error())
        return -1;

    _file.seek(target);
    return 0;
}

long int FileHandlerAFP::tell() { return static_cast<long>(_file.tell()); }

size_t FileHandlerAFP::read(void *ptr, size_t size, size_t count)
{
    const size_t wanted = size * count;
    size_t done = 0;

    // One read may return less than it was asked for; only 0 is the end.
    while (done < wanted)
    {
        const int result = _file.read(static_cast<char *>(ptr) + done, wanted - done);
        if (result <= 0)
            break;
        done += result;
    }

    return size != 0 ? done / size : 0;
}

size_t FileHandlerAFP::write(const void *ptr, size_t size, size_t count)
{
    const size_t wanted = size * count;
    size_t done = 0;

    while (done < wanted)
    {
        const int result = _file.write(static_cast<const char *>(ptr) + done, wanted - done);
        if (result <= 0)
            break;
        done += result;
    }

    return size != 0 ? done / size : 0;
}

// Each write has already gone to the server.
int FileHandlerAFP::flush() { return 0; }
