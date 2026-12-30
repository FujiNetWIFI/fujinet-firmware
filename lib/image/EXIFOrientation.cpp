#include "EXIFOrientation.h"

#include "global_types.h"

#include <cstdint>
#include <cstring>

namespace
{
const uint8_t kEXIFMagic[] = {'E', 'x', 'i', 'f', 0, 0};
constexpr uint16_t kTIFFMagic = 42;
constexpr uint16_t kOrientationTag = 0x0112;
constexpr uint16_t kTypeShort = 3;

// EXIF data is a TIFF file, which says in its first two bytes how its SHORTs and LONGs are
// stored: "II" for little endian, "MM" for big endian.
struct __attribute__((packed)) EXIFPrefix
{
    uint8_t magic[sizeof(kEXIFMagic)];
    char byteOrder[2];
};

template <typename Short, typename Long>
struct __attribute__((packed)) TIFFHeader
{
    Short magic;
    Long directory; // counted from the byte order
};

template <typename Short, typename Long>
struct __attribute__((packed)) TIFFEntry
{
    Short tag;
    Short type;
    Long count;
    Short value; // of a single SHORT
    uint8_t unused[2];
};

// The segment body, read front to back and never past its end.
class EXIFBody
{
public:
    EXIFBody(ImageReader &reader, size_t bodyLen) : _reader(reader), _left(bodyLen) {}

    template <typename Field>
    success_is_true take(Field &field)
    {
        if (sizeof(field) > _left)
            RETURN_ERROR_AS_FALSE();
        const size_t got = _reader.readn(reinterpret_cast<uint8_t *>(&field), sizeof(field));
        _left -= got;
        RETURN_SUCCESS_IF(got == sizeof(field));
    }

    success_is_true skip(size_t count)
    {
        if (count > _left)
            RETURN_ERROR_AS_FALSE();
        const size_t got = _reader.skip(count);
        _left -= got;
        RETURN_SUCCESS_IF(got == count);
    }

    size_t left() const { return _left; }

private:
    ImageReader &_reader;
    size_t _left;
};

// The orientation value, or 0 if there is none.
template <typename Short, typename Long>
uint16_t find_in_directory(EXIFBody &body)
{
    TIFFHeader<Short, Long> header;
    constexpr size_t kHeaderEnd = sizeof(EXIFPrefix::byteOrder) + sizeof(header);
    if (body.take(header).is_error() || header.magic != kTIFFMagic ||
        header.directory < kHeaderEnd || body.skip(header.directory - kHeaderEnd).is_error())
        return 0;
    Short entries;
    if (body.take(entries).is_error())
        return 0;
    for (uint16_t todo = entries; todo; todo--)
    {
        TIFFEntry<Short, Long> entry;
        if (body.take(entry).is_error())
            return 0;
        if (entry.tag == kOrientationTag)
            return entry.type == kTypeShort && entry.count == 1 ? entry.value : uint16_t{0};
    }
    return 0;
}

uint16_t find_orientation(EXIFBody &body)
{
    EXIFPrefix prefix;
    if (body.take(prefix).is_error() ||
        memcmp(prefix.magic, kEXIFMagic, sizeof(kEXIFMagic)) != 0)
        return 0;
    if (memcmp(prefix.byteOrder, "II", sizeof(prefix.byteOrder)) == 0)
        return find_in_directory<u16le_t, u32le_t>(body);
    if (memcmp(prefix.byteOrder, "MM", sizeof(prefix.byteOrder)) == 0)
        return find_in_directory<u16be_t, u32be_t>(body);
    return 0;
}
} // namespace

IMAGE_ERROR read_exif_orientation(ImageReader &reader, size_t bodyLen,
                                  Orientation &orientation)
{
    EXIFBody body(reader, bodyLen);
    const uint16_t value = find_orientation(body);
    if (body.skip(body.left()).is_error())
        return IMAGE_ERROR::TRUNCATED;
    if (value != 0)
        orientation = Orientation::fromEXIF(value);
    return IMAGE_ERROR::NONE;
}
