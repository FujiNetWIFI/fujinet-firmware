#ifndef HOSTSTUBS_H
#define HOSTSTUBS_H

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "fnFile.h"

// Each 256-byte stretch differs from its neighbours, so a dropped or reordered block shows.
inline std::vector<uint8_t> make_image(size_t length)
{
    std::vector<uint8_t> image(length);
    for (size_t idx = 0; idx < length; idx++)
        image[idx] = (uint8_t)(idx * 7 + idx / 256);
    return image;
}

// An in-memory image that counts closes. Its creator owns it, so close() never
// deletes it and a second close or a use after close is recorded, not a crash.
class MemFile : public FileHandler
{
public:
    explicit MemFile(const std::vector<uint8_t> &image) : _own(image), _image(&_own) {}
    MemFile(const MemFile &) = delete;
    MemFile &operator=(const MemFile &) = delete;

    // A handle on image itself rather than a copy, so a write through one
    // handle shows through every other handle on the same image.
    static std::unique_ptr<MemFile> sharing(std::vector<uint8_t> &image)
    {
        return std::unique_ptr<MemFile>(new MemFile(Shared{}, &image));
    }

    const std::vector<uint8_t> &contents() const { return *_image; }

    int closes = 0;
    int reads = 0;
    // Bytes written since the last flush.
    size_t unflushed = 0;
    bool usedAfterClose = false;

    // A handle opened "rb": every write fails, as it does on a file opened read-only.
    bool readOnly = false;

    int close(bool) override
    {
        closes++;
        return 0;
    }

    int seek(long int off, int whence) override
    {
        touch();
        long base = whence == SEEK_SET ? 0 : whence == SEEK_CUR ? _pos : (long)_image->size();
        if (base + off < 0)
            return -1;
        _pos = base + off;
        return 0;
    }

    long int tell() override
    {
        touch();
        return _pos;
    }

    size_t read(void *ptr, size_t size, size_t n) override
    {
        touch();
        reads++;
        size_t want = size * n;
        size_t left = _pos < (long)_image->size() ? _image->size() - _pos : 0;
        size_t got = want < left ? want : left;
        memcpy(ptr, _image->data() + _pos, got);
        _pos += got;
        return size ? got / size : 0;
    }

    // Grows the image when the write runs past its end, as a file would.
    size_t write(const void *ptr, size_t size, size_t n) override
    {
        touch();
        if (readOnly)
            return 0;
        size_t length = size * n;
        if (_pos + length > _image->size())
            _image->resize(_pos + length);
        memcpy(_image->data() + _pos, ptr, length);
        _pos += length;
        unflushed += length;
        return n;
    }

    int flush() override
    {
        touch();
        unflushed = 0;
        return 0;
    }

private:
    struct Shared {};
    MemFile(Shared, std::vector<uint8_t> *image) : _image(image) {}

    void touch()
    {
        if (closes)
            usedAfterClose = true;
    }

    std::vector<uint8_t> _own;
    std::vector<uint8_t> *_image;
    long _pos = 0;
};

// Files the fujiHost stub serves by path, every handle it opened on them, and
// the prefix it reports.
struct HostFiles
{
    std::map<std::string, std::vector<uint8_t>> files;
    std::vector<std::unique_ptr<MemFile>> opened;
    std::string prefix;
    // Every handle opened fails its writes, as on a host that can't write the image.
    bool readOnly = false;

    void reset()
    {
        files.clear();
        opened.clear();
        prefix.clear();
        readOnly = false;
    }
};

extern HostFiles host_files;

#endif // HOSTSTUBS_H
