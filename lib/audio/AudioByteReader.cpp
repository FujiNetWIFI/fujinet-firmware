#include "AudioByteReader.h"

#include <algorithm>

namespace audio::detail
{
Transfer operation_status(const Operation &operation) noexcept
{
    if (operation.cancelled())
        return {Flow::Cancelled};
    if (operation.expired())
        return {Flow::Failure, 0, Error::Timeout};
    return {Flow::Data};
}

static Transfer read_some(ByteSource &source, std::span<uint8_t> bytes,
                          const Operation &operation) noexcept
{
    auto result = operation_status(operation);
    if (result.flow != Flow::Data)
        return result;
    result = source.read(bytes, operation);
    if (result.flow == Flow::Data ? result.count == 0 || result.count > bytes.size()
                                  : result.count != 0)
        return {Flow::Failure, 0, Error::Source};
    if (result.flow == Flow::Failure && result.error == Error::None)
        result.error = Error::Source;
    return result;
}

Transfer read_exact(ByteSource &source, std::span<uint8_t> bytes, size_t &filled,
                    const Operation &operation) noexcept
{
    while (filled < bytes.size())
    {
        const auto result = read_some(source, bytes.subspan(filled), operation);
        if (result.flow != Flow::Data)
            return result;
        filled += result.count;
    }
    return {Flow::Data, filled};
}

Transfer skip_bytes(ByteSource &source, uint64_t &remaining, const Operation &operation) noexcept
{
    std::array<uint8_t, 256> scratch;
    while (remaining != 0)
    {
        const auto count = static_cast<size_t>(std::min<uint64_t>(remaining, scratch.size()));
        const auto result = read_some(source, std::span(scratch).first(count), operation);
        if (result.flow != Flow::Data)
            return require_bytes(result);
        remaining -= result.count;
    }
    return {Flow::Data};
}

Transfer require_bytes(Transfer result) noexcept
{
    if (result.flow == Flow::End)
        return {Flow::Failure, 0, Error::Truncated, result.evidence};
    return result;
}

ProducerOpen opening_result(const Transfer &result) noexcept
{
    if (result.flow == Flow::WouldBlock)
        return {Error::None, {}, {}, ProducerStart::WouldBlock};
    if (result.flow == Flow::Cancelled)
        return {Error::Closed, {}, {}};
    return {require_bytes(result).error, {}, {}};
}
} // namespace audio::detail
