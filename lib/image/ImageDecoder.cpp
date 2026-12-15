#include "ImageDecoder.h"

#include "GIFDecoder.h"
#include "JPEGDecoder.h"
#include "PNGDecoder.h"

#include <cstring>

namespace
{
struct Signature
{
    const uint8_t *magic;
    size_t magicLen;
    size_t minLen; // bytes needed before the match counts
    std::unique_ptr<ImageDecoder> (*make)();
};

template <typename T> std::unique_ptr<ImageDecoder> make_decoder()
{
    return std::make_unique<T>();
}

const uint8_t kJPEGMagic[] = {0xFF, 0xD8};
const uint8_t kPNGMagic[] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
const uint8_t kGIF87Magic[] = {'G', 'I', 'F', '8', '7', 'a'};
const uint8_t kGIF89Magic[] = {'G', 'I', 'F', '8', '9', 'a'};

const Signature kSignatures[] = {
    {kJPEGMagic, sizeof(kJPEGMagic), 3, make_decoder<JPEGDecoder>},
    {kPNGMagic, sizeof(kPNGMagic), sizeof(kPNGMagic), make_decoder<PNGDecoder>},
    {kGIF87Magic, sizeof(kGIF87Magic), sizeof(kGIF87Magic), make_decoder<GIFDecoder>},
    {kGIF89Magic, sizeof(kGIF89Magic), sizeof(kGIF89Magic), make_decoder<GIFDecoder>},
};
} // namespace

std::unique_ptr<ImageDecoder> ImageDecoder::forSignature(const uint8_t *head, size_t len)
{
    for (const Signature &signature : kSignatures)
    {
        if (len >= signature.minLen && memcmp(head, signature.magic, signature.magicLen) == 0)
            return signature.make();
    }
    return nullptr;
}
