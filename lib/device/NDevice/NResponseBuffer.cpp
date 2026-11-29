#include "NResponseBuffer.h"

#include <stdio.h>

void NResponseBuffer::set(std::string data)
{
    _data = std::move(data);
    _cursor = 0;
    _holds = true;
}

void NResponseBuffer::clear()
{
    _data.clear();
    _cursor = 0;
    _holds = false;
}

std::string NResponseBuffer::read(size_t length)
{
    std::string out = _data.substr(_cursor, length);
    _cursor += out.size();
    return out;
}

off_t NResponseBuffer::seek(off_t offset, int whence)
{
    off_t base;

    switch (whence)
    {
    case SEEK_SET:
        base = 0;
        break;
    case SEEK_CUR:
        base = static_cast<off_t>(_cursor);
        break;
    case SEEK_END:
        base = static_cast<off_t>(_data.size());
        break;
    default:
        return -1;
    }

    off_t target = base + offset;
    if (target < 0 || target > static_cast<off_t>(_data.size()))
        return -1;

    _cursor = static_cast<size_t>(target);
    return target;
}
