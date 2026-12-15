#include "JPEGHeader.h"

#include "global_types.h"
#include "image_rom.h"

#include <cstring>

namespace
{
constexpr size_t kMaxHeaderBytes = 48 * 1024;

struct __attribute__((packed)) SegmentLength
{
    u16be_t length;
};

bool is_sof(int marker)
{
    return marker >= 0xC0 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC;
}

bool is_kept(int marker)
{
    return marker == 0xDB || marker == 0xC4 || marker == 0xDD || marker == 0xDA || is_sof(marker);
}
} // namespace

IMAGE_ERROR JPEGHeader::append(const uint8_t *data, size_t count)
{
    if (_size + count > kMaxHeaderBytes)
        return IMAGE_ERROR::TOO_LARGE;
    if (_size + count > _capacity)
    {
        size_t newCapacity = _capacity ? _capacity * 2 : 1024;
        while (newCapacity < _size + count)
            newCapacity *= 2;
        ImageBuffer<uint8_t> grown = image_buffer<uint8_t>(newCapacity);
        if (!grown)
            return IMAGE_ERROR::NO_MEMORY;
        if (_size)
            memcpy(grown.get(), _buffer.get(), _size);
        _buffer = std::move(grown);
        _capacity = newCapacity;
    }
    memcpy(_buffer.get() + _size, data, count);
    _size += count;
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGHeader::read(ImageReader &reader)
{
    uint8_t soi[2];
    if (reader.readn(soi, sizeof(soi)) != sizeof(soi))
        return IMAGE_ERROR::TRUNCATED;
    for (;;)
    {
        int byte = reader.get();
        if (byte < 0)
            return IMAGE_ERROR::TRUNCATED;
        if (byte != 0xFF)
            continue;
        int marker;
        do
        {
            marker = reader.get();
            if (marker < 0)
                return IMAGE_ERROR::TRUNCATED;
        } while (marker == 0xFF);
        if (marker == 0 || marker == 0x01 || (marker >= 0xD0 && marker <= 0xD8))
            continue;
        if (marker == 0xD9)
            return IMAGE_ERROR::CORRUPT;
        SegmentLength segment;
        if (reader.readn(reinterpret_cast<uint8_t *>(&segment), sizeof(segment)) != sizeof(segment))
            return IMAGE_ERROR::TRUNCATED;
        size_t segLen = segment.length;
        if (segLen < 2)
            return IMAGE_ERROR::CORRUPT;
        size_t bodyLen = segLen - 2;
        if (!is_kept(marker))
        {
            if (reader.skip(bodyLen) != bodyLen)
                return IMAGE_ERROR::TRUNCATED;
            continue;
        }
        uint8_t head[4] = {0xFF, static_cast<uint8_t>(marker), 0, 0};
        memcpy(head + 2, &segment, sizeof(segment));
        IMAGE_ERROR result = append(head, sizeof(head));
        if (result != IMAGE_ERROR::NONE)
            return result;
        uint8_t chunk[128];
        while (bodyLen)
        {
            size_t want = bodyLen < sizeof(chunk) ? bodyLen : sizeof(chunk);
            if (reader.readn(chunk, want) != want)
                return IMAGE_ERROR::TRUNCATED;
            result = append(chunk, want);
            if (result != IMAGE_ERROR::NONE)
                return result;
            bodyLen -= want;
        }
        if (marker == 0xDA)
            return IMAGE_ERROR::NONE;
    }
}

bool JPEGHeader::romAccepts() const
{
    const uint8_t *hdr = _buffer.get();
    size_t pos = 0;
    bool haveSof = false;
    while (pos + 4 <= _size)
    {
        int marker = hdr[pos + 1];
        size_t segLen = reinterpret_cast<const SegmentLength *>(hdr + pos + 2)->length;
        const uint8_t *body = hdr + pos + 4;
        size_t bodyLen = segLen - 2;
        pos += 2 + segLen;
        if (bodyLen > JD_SZBUF)
            return false;
        if (is_sof(marker))
        {
            if (marker != 0xC0 || haveSof)
                return false;
            haveSof = true;
            if (bodyLen < 15 || body[0] != 8 || body[5] != 3)
                return false;
            for (int comp = 0; comp < 3; comp++)
            {
                int sampling = body[7 + 3 * comp];
                if (comp == 0 ? (sampling != 0x11 && sampling != 0x21 && sampling != 0x22) : sampling != 0x11)
                    return false;
                if (body[8 + 3 * comp] > 3)
                    return false;
            }
        }
        else if (marker == 0xDB)
        {
            size_t off = 0;
            while (off < bodyLen)
            {
                if (bodyLen - off < 65 || (body[off] & 0xF0))
                    return false;
                off += 65;
            }
        }
        else if (marker == 0xC4)
        {
            size_t off = 0;
            while (off < bodyLen)
            {
                if (bodyLen - off < 17 || (body[off] & 0xEE))
                    return false;
                size_t symbols = 0;
                for (int idx = 1; idx <= 16; idx++)
                    symbols += body[off + idx];
                if (bodyLen - off < 17 + symbols)
                    return false;
                if (!(body[off] >> 4))
                    for (size_t idx = 0; idx < symbols; idx++)
                        if (body[off + 17 + idx] > 11)
                            return false;
                off += 17 + symbols;
            }
        }
        else if (marker == 0xDA)
        {
            if (!haveSof || bodyLen < 1 || body[0] != 3 || bodyLen < 1 + 6 + 3)
                return false;
            // TJpgDec takes only 0x00/0x11 here and always uses table set 0 for Y, 1 for chroma
            for (int comp = 0; comp < 3; comp++)
                if (body[2 + 2 * comp] != (comp ? 0x11 : 0x00))
                    return false;
        }
    }
    return haveSof;
}
