#ifndef FUJINET_AUDIO_BUFFERED_SOURCE_H
#define FUJINET_AUDIO_BUFFERED_SOURCE_H

#include "AudioSource.h"

namespace audio
{
// Assembly owns the source and charges the supplied storage to the session.
class BufferedSource final : public ByteSource
{
public:
    BufferedSource(ByteSource &source, std::span<uint8_t> storage) noexcept
        : _source(source), _storage(storage) {}
    Error open(std::string_view locator, const Operation &operation) noexcept override;
    SourceInfo info() const noexcept override { return _source.info(); }
    Transfer read(std::span<uint8_t> bytes, const Operation &operation) noexcept override;
    SeekResult seek_bytes(uint64_t offset, const Operation &operation) noexcept override;

private:
    ByteSource &_source;
    std::span<uint8_t> _storage;
    std::span<const uint8_t> _ready;
    std::optional<Transfer> _terminal;
    bool _lost = false;
};
} // namespace audio
#endif
