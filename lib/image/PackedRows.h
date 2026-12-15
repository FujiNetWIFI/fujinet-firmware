#ifndef PACKED_ROWS_H
#define PACKED_ROWS_H

#include <cstddef>
#include <cstdint>

// Receives one row of palette indices, one per pixel, as a ditherer finishes it.
class IndexRowSink
{
public:
    virtual ~IndexRowSink() = default;
    virtual void row(int posY, const uint8_t *indices) = 0;
};

// Where a row of a frame lands in the packet; a screen whose memory is not row after row
// supplies its own.
class RowLayout
{
public:
    virtual ~RowLayout() = default;
    virtual size_t rowOffset(int posY, size_t rowBytes) const = 0;
    virtual size_t frameBytes(int height, size_t rowBytes) const = 0;
};

// Row after row, top to bottom.
const RowLayout &linear_rows();

// Packs indices of bpp bits (1, 2, 4 or 8), leftmost pixel in the high bits, each row starting
// on a byte boundary. The frame must be zeroed.
class PackedRowSink : public IndexRowSink
{
public:
    PackedRowSink(uint8_t *frame, int width, int bpp, const RowLayout &layout);

    void row(int posY, const uint8_t *indices) override;

private:
    uint8_t *_frame;
    int _width;
    int _bpp;
    size_t _rowBytes;
    const RowLayout &_layout;
};

#endif // PACKED_ROWS_H
