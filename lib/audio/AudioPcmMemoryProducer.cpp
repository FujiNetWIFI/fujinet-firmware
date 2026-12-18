#include "AudioPcmMemoryProducer.h"

#include <algorithm>
#include <new>

#include "AudioByteReader.h"

namespace audio
{
namespace
{
class PcmMemoryProducer final : public PcmProducer
{
public:
    explicit PcmMemoryProducer(const PcmMemory &memory) noexcept : _memory(memory) {}

    ProducerOpen open(std::string_view, const Operation &operation) noexcept override
    {
        const auto status = detail::operation_status(operation);
        if (status.flow != Flow::Data)
            return detail::opening_result(status);
        const auto format = _memory.format;
        if (format.rate == 0 || format.channels == 0 || format.channels > max_block_samples ||
            format.encoding != SampleEncoding::Signed16 || _memory.samples.size() % format.channels)
            return {Error::Invalid, {}, {}};
        _opened = true;
        return {Error::None, format, _memory.samples.size() / format.channels,
                ProducerStart::Ready, SeekCapability::RandomAccess};
    }

    SeekResult seek_frames(uint64_t frame, const Operation &operation) noexcept override
    {
        if (operation.cancelled() || operation.expired())
            return {operation.cancelled() ? Error::Closed : Error::Timeout};
        if (!_opened || frame > _memory.samples.size() / _memory.format.channels)
            return {Error::Invalid};
        _cursor = static_cast<size_t>(frame) * _memory.format.channels;
        return {Error::None, SeekCursor::Positioned};
    }

    Transfer read(PcmBuffer output, const Operation &operation) noexcept override
    {
        const auto status = detail::operation_status(operation);
        if (status.flow != Flow::Data)
            return status;
        const auto channels = _memory.format.channels;
        if (!_opened || output.format != _memory.format || output.samples.size() < channels)
            return {Flow::Failure, 0, Error::Invalid};
        const auto available = std::min(output.samples.size(), _memory.samples.size() - _cursor);
        const auto frames = std::min(available, max_block_samples) / channels;
        if (frames == 0)
            return {Flow::End, 0, Error::None, {}, MediaIntegrity::FramingComplete};
        const auto count = frames * channels;
        std::copy_n(_memory.samples.data() + _cursor, count, output.samples.begin());
        _cursor += count;
        return {Flow::Data, frames};
    }

private:
    PcmMemory _memory;
    size_t _cursor = 0;
    bool _opened = false;
};
} // namespace

ProducerAdapter memory_pcm_producer(const PcmMemory &memory) noexcept
{
    return {{0, 0, 0, sizeof(PcmMemoryProducer), 0, 1},
            [](const void *context) noexcept -> std::unique_ptr<PcmProducer> {
                return std::unique_ptr<PcmProducer>(
                    new (std::nothrow) PcmMemoryProducer(*static_cast<const PcmMemory *>(context)));
            },
            &memory};
}
} // namespace audio
