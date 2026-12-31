#include "JPEGHeader.h"

#include "EXIFOrientation.h"
#include "global_types.h"
#include "image_rom.h"

#include <cstring>

namespace
{
constexpr size_t kMaxHeaderBytes = 48 * 1024;

bool is_kept(JPEG_MARKER marker)
{
    return marker == JPEG_MARKER::DQT || marker == JPEG_MARKER::DHT ||
           marker == JPEG_MARKER::DRI || marker == JPEG_MARKER::SOS || is_sof(marker);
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

IMAGE_ERROR JPEGHeader::keep_segment(ImageReader &reader, JPEG_MARKER marker, size_t bodyLen)
{
    SegmentHead head;
    head.prefix = kJPEGMarkerPrefix;
    head.marker = static_cast<uint8_t>(marker);
    head.segment.length = static_cast<uint16_t>(bodyLen + sizeof(head.segment));
    IMAGE_ERROR result = append(reinterpret_cast<const uint8_t *>(&head), sizeof(head));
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
    return IMAGE_ERROR::NONE;
}

IMAGE_ERROR JPEGHeader::read(ImageReader &reader)
{
    uint8_t soi[2];
    if (reader.readn(soi, sizeof(soi)) != sizeof(soi))
        return IMAGE_ERROR::TRUNCATED;
    for (;;)
    {
        JPEG_MARKER marker = next_marker(reader);
        if (marker == JPEG_MARKER::END_OF_STREAM)
            return IMAGE_ERROR::TRUNCATED;
        if (is_standalone(marker))
            continue;
        if (marker == JPEG_MARKER::EOI)
            return IMAGE_ERROR::CORRUPT;
        size_t bodyLen;
        IMAGE_ERROR result = read_segment_length(reader, &bodyLen);
        if (result != IMAGE_ERROR::NONE)
            return result;
        if (marker == JPEG_MARKER::APP1)
        {
            result = read_exif_orientation(reader, bodyLen, _orientation);
            if (result != IMAGE_ERROR::NONE)
                return result;
            continue;
        }
        if (!is_kept(marker))
        {
            if (reader.skip(bodyLen) != bodyLen)
                return IMAGE_ERROR::TRUNCATED;
            continue;
        }
        result = keep_segment(reader, marker, bodyLen);
        if (result != IMAGE_ERROR::NONE)
            return result;
        if (marker == JPEG_MARKER::SOS)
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
        JPEG_MARKER marker = static_cast<JPEG_MARKER>(hdr[pos + 1]);
        size_t segLen = reinterpret_cast<const SegmentLength *>(hdr + pos + 2)->length;
        const uint8_t *body = hdr + pos + 4;
        size_t bodyLen = segLen - 2;
        pos += 2 + segLen;
        if (bodyLen > JD_SZBUF)
            return false;
        if (is_sof(marker))
        {
            if (marker != JPEG_MARKER::SOF0 || haveSof)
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
        else if (marker == JPEG_MARKER::DQT)
        {
            size_t off = 0;
            while (off < bodyLen)
            {
                if (bodyLen - off < 65 || (body[off] & 0xF0))
                    return false;
                off += 65;
            }
        }
        else if (marker == JPEG_MARKER::DHT)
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
        else if (marker == JPEG_MARKER::SOS)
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
