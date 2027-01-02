#ifndef MEMORY_SOURCE_H
#define MEMORY_SOURCE_H

#include "ImageSource.h"

#include <cstring>
#include <string>
#include <vector>

// Delivers a buffer in network-sized pieces, like an HTTP body.
class MemorySource : public ImageSource
{
public:
    explicit MemorySource(const std::vector<uint8_t> &bytes)
        : _bytes(bytes.data()), _size(bytes.size())
    {
    }
    explicit MemorySource(const std::string &bytes)
        : _bytes(reinterpret_cast<const uint8_t *>(bytes.data())), _size(bytes.size())
    {
    }

    size_t read(uint8_t *buf, size_t max) override
    {
        size_t count = _size - _pos;
        if (count > max)
            count = max;
        if (count > 1000)
            count = 1000;
        // An empty vector's data() may be null, which memcpy doesn't allow even for 0 bytes.
        if (count == 0)
            return 0;
        memcpy(buf, _bytes + _pos, count);
        _pos += count;
        return count;
    }

private:
    const uint8_t *_bytes;
    size_t _size;
    size_t _pos = 0;
};

#endif // MEMORY_SOURCE_H
