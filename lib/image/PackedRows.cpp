#include "PackedRows.h"

namespace
{
class LinearRows : public RowLayout
{
public:
    size_t rowOffset(int posY, size_t rowBytes) const override
    {
        return posY * rowBytes;
    }

    size_t frameBytes(int height, size_t rowBytes) const override
    {
        return height * rowBytes;
    }
};
} // namespace

const RowLayout &linear_rows()
{
    static const LinearRows kLinear;
    return kLinear;
}

PackedRowSink::PackedRowSink(uint8_t *frame, int width, int bpp, const RowLayout &layout)
    : _frame(frame), _width(width), _bpp(bpp),
      _rowBytes((static_cast<size_t>(width) * bpp + 7) / 8), _layout(layout)
{
}

void PackedRowSink::row(int posY, const uint8_t *indices)
{
    const int ppb = 8 / _bpp;
    uint8_t *dest = _frame + _layout.rowOffset(posY, _rowBytes);
    for (int posX = 0; posX < _width; posX++)
    {
        const int shift = 8 - _bpp * (posX % ppb + 1);
        dest[posX / ppb] |= static_cast<uint8_t>(indices[posX] << shift);
    }
}

PlaneRowSink::PlaneRowSink(uint8_t *frame, int width, int height, int planes)
    : _frame(frame), _width(width), _planes(planes),
      _rowBytes((static_cast<size_t>(width) + 7) / 8), _planeBytes(_rowBytes * height)
{
}

void PlaneRowSink::row(int posY, const uint8_t *indices)
{
    uint8_t *rowStart = _frame + static_cast<size_t>(posY) * _rowBytes;
    for (int posX = 0; posX < _width; posX++)
    {
        const int plane = indices[posX] - 1;
        if (plane >= 0 && plane < _planes)
            rowStart[plane * _planeBytes + posX / 8] |=
                static_cast<uint8_t>(0x80 >> (posX % 8));
    }
}
