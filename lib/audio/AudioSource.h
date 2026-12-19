#ifndef FUJINET_AUDIO_SOURCE_H
#define FUJINET_AUDIO_SOURCE_H

#include "AudioTypes.h"

namespace audio
{
struct SourceInfo
{
    SeekCapability seek = SeekCapability::Sequential;
    std::optional<uint64_t> bytes;
};

class ByteSource
{
public:
    virtual ~ByteSource() = default;
    virtual Error open(std::string_view locator, const Operation &operation) noexcept = 0;
    virtual SourceInfo info() const noexcept = 0;
    // Data counts bytes. Return useful bytes before sticky EOF or failure.
    virtual Transfer read(std::span<uint8_t> bytes, const Operation &operation) noexcept = 0;
    // On success the next read starts at this absolute offset, with fresh EOF state.
    virtual SeekResult seek_bytes(uint64_t, const Operation &) noexcept { return {}; }
};
} // namespace audio
#endif
