#pragma once

#include <doctest/doctest.h>

#include <cstdio>
#include <cstring>
#include <vector>

#include "mediaType2MG.h"

namespace
{

// The build forces FNIO_IS_STDIO for this target, so fnFile is std::FILE.
#define TWOMG_TEST_FILE "mediatype2mg_test.tmp"

const uint16_t BLOCKS = 16;

// A 64-byte 2MG header, with an optional high-score marker at offset 48
void put_header(fnFile *fp, const uint8_t *marker = nullptr)
{
    uint8_t h[64] = {'2', 'I', 'M', 'G', 'F', 'U', 'J', 'I', 64, 0, 1, 0, 1, 0, 0, 0};
    h[0x14] = BLOCKS;
    h[0x18] = 64;
    if (marker)
        memcpy(&h[48], marker, 6);
    REQUIRE(fwrite(h, 1, sizeof(h), fp) == sizeof(h));
}

// Writes the image to a fresh temp file and returns its size
uint32_t make_image(fnFile *fp, bool header, const uint8_t *marker = nullptr)
{
    if (header)
        put_header(fp, marker);
    uint8_t blk[512];
    for (uint16_t b = 0; b < BLOCKS; b++)
    {
        memset(blk, 0xA0 + b, sizeof(blk));
        REQUIRE(fwrite(blk, 1, sizeof(blk), fp) == sizeof(blk));
    }
    uint32_t size = (uint32_t)ftell(fp);
    rewind(fp);
    return size;
}

bool block_is(MediaType &m, uint16_t b)
{
    uint8_t blk[512] = {};
    uint16_t count = sizeof(blk);
    return m.read(b, &count, blk).is_success() && blk[0] == (uint8_t)(0xA0 + b)
        && blk[511] == (uint8_t)(0xA0 + b);
}

uint32_t le(const std::vector<uint8_t> &b, size_t off, size_t n)
{
    uint32_t v = 0;
    for (size_t i = 0; i < n; i++)
        v |= (uint32_t)b[off + i] << (8 * i);
    return v;
}

} // namespace
