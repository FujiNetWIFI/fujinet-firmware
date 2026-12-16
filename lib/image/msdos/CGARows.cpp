#include "CGARows.h"

namespace
{
constexpr size_t kBankStride = 8192;

class CGARows : public RowLayout
{
public:
    size_t rowOffset(int posY, size_t rowBytes) const override
    { return (posY & 1) * kBankStride + (posY >> 1) * rowBytes; }

    size_t frameBytes(int height, size_t rowBytes) const override
    { return kBankStride + (height / 2) * rowBytes; }
};
} // namespace

const RowLayout &cga_rows()
{
    static const CGARows kRows;
    return kRows;
}
