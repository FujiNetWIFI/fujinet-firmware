#include "AudioBufferedSource.h"
#include "AudioByteReader.h"

#include <algorithm>

namespace audio
{
Error BufferedSource::open(std::string_view locator, const Operation &operation) noexcept
{
    const auto opened = _source.open(locator, operation);
    if (opened == Error::None)
    {
        _ready = {};
        _terminal.reset();
        _lost = false;
    }
    return opened;
}

Transfer BufferedSource::read(std::span<uint8_t> bytes, const Operation &operation) noexcept
{
    const auto status = detail::operation_status(operation);
    if (status.flow != Flow::Data)
        return status;
    if (_lost || bytes.empty())
        return {Flow::Failure, 0, _lost ? Error::Source : Error::Invalid};
    if (_ready.empty())
    {
        if (_terminal)
            return *_terminal;
        const auto destination = bytes.size() >= _storage.size() ? bytes : _storage;
        auto result = _source.read(destination, operation);
        if (result.flow == Flow::Data ? !result.count || result.count > destination.size()
                                      : result.count != 0)
            result = {Flow::Failure, 0, Error::Source};
        if (result.flow != Flow::Data)
        {
            if (result.flow == Flow::End || result.flow == Flow::Failure)
                _terminal = result;
            return result;
        }
        if (destination.data() == bytes.data())
        {
            const auto after_read = detail::operation_status(operation);
            return after_read.flow == Flow::Data ? result : after_read;
        }
        _ready = _storage.first(result.count);
        const auto after_refill = detail::operation_status(operation);
        if (after_refill.flow != Flow::Data)
            return after_refill;
    }
    const auto count = std::min(_ready.size(), bytes.size());
    std::ranges::copy(_ready.first(count), bytes.begin());
    _ready = _ready.subspan(count);
    return {Flow::Data, count};
}

SeekResult BufferedSource::seek_bytes(uint64_t offset, const Operation &operation) noexcept
{
    const auto status = detail::operation_status(operation);
    if (status.flow != Flow::Data)
        return {status.flow == Flow::Cancelled ? Error::Closed : status.error,
                _lost ? SeekCursor::Lost : SeekCursor::Unchanged};
    auto result = _source.seek_bytes(offset, operation);
    if (result.error == Error::None || result.cursor == SeekCursor::Lost)
    {
        _ready = {};
        _terminal.reset();
        _lost = result.error != Error::None || result.cursor != SeekCursor::Positioned;
        if (_lost && result.error == Error::None)
            return {Error::Source, SeekCursor::Lost};
    }
    if (_lost)
        result.cursor = SeekCursor::Lost;
    return result;
}
} // namespace audio
