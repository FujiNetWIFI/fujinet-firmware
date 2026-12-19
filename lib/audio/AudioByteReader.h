#ifndef FUJINET_AUDIO_BYTE_READER_H
#define FUJINET_AUDIO_BYTE_READER_H

#include "AudioPcm.h"

namespace audio::detail
{
Transfer read_exact(ByteSource &source, std::span<uint8_t> bytes, size_t &filled,
                    const Operation &operation) noexcept;
Transfer skip_bytes(ByteSource &source, uint64_t &remaining, const Operation &operation) noexcept;
Transfer operation_status(const Operation &operation) noexcept;
Transfer require_bytes(Transfer result) noexcept;
ProducerOpen opening_result(const Transfer &result) noexcept;
} // namespace audio::detail
#endif
