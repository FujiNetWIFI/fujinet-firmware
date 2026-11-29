#ifndef NRESPONSEBUFFER_H
#define NRESPONSEBUFFER_H

#include <string>
#include <sys/types.h>

/**
 * The response an N: device serves to its client, such as a query's value. It
 * outlives the parser that made it. While it holds a response, READ, STATUS,
 * SEEK and TELL serve it instead of the network stream.
 */
class NResponseBuffer
{
    std::string _data;
    size_t _cursor = 0;
    bool _holds = false;

public:
    void set(std::string data);
    void clear();

    // True from set() until clear(), even once everything has been read.
    bool holdsResponse() const { return _holds; }

    size_t available() const { return _data.size() - _cursor; }

    // The whole response, whatever has been read.
    const std::string &data() const { return _data; }

    // Up to length bytes from the cursor, which moves past them.
    std::string read(size_t length);

    // SEEK_SET, SEEK_CUR or SEEK_END. Returns the new position, or -1 and
    // leaves the cursor alone if it would land outside the response.
    off_t seek(off_t offset, int whence);

    size_t tell() const { return _cursor; }
};

#endif /* NRESPONSEBUFFER_H */
