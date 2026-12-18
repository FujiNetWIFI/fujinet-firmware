#include "AudioWavDecoder.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <new>

#include "AudioByteReader.h"
#include "global_types.h"

namespace audio
{
namespace
{
constexpr uint64_t max_metadata_bytes = 64 * 1024;
constexpr size_t max_chunks = 256;
constexpr std::array<std::string_view, 3> mime_types{"audio/wav", "audio/wave", "audio/x-wav"};

template <typename Value>
Value read_little_endian(const uint8_t *bytes) noexcept
{
    Value value;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}

bool matches_wav(std::span<const uint8_t> prefix) noexcept
{
    return prefix.size() >= 4 && std::memcmp(prefix.data(), "RIFF", 4) == 0 &&
           (prefix.size() < 12 || std::memcmp(prefix.data() + 8, "WAVE", 4) == 0);
}
} // namespace

CodecAdapter wav_codec() noexcept
{
    return {{0, 1, 0, sizeof(WavDecoder), 0, 1},
            [](const void *) noexcept -> std::unique_ptr<Decoder> {
                return std::unique_ptr<Decoder>(new (std::nothrow) WavDecoder);
            },
            nullptr, matches_wav, ".wav", mime_types};
}

ProducerOpen WavDecoder::open(std::string_view, const Operation &operation) noexcept
{
    if (!_source)
        return {Error::Invalid, {}, {}};
    const auto result = scan(operation);
    if (result.flow != Flow::Data)
        return detail::opening_result(result);
    if (!_data || _stage != Stage::Pcm)
        return {Error::Decode, {}, {}};
    return {Error::None, _format, _data->bytes / _frame_bytes, ProducerStart::Ready,
            _source->info().seek};
}

SeekResult WavDecoder::seek_frames(uint64_t frame, const Operation &operation) noexcept
{
    const auto previous = _cursor_lost ? SeekCursor::Lost : SeekCursor::Unchanged;
    if (!_data || _source->info().seek != SeekCapability::RandomAccess)
        return {Error::Unsupported, previous};
    if (frame > _data->bytes / _frame_bytes)
        return {Error::Invalid, previous};
    if (operation.cancelled() || operation.expired())
        return {operation.cancelled() ? Error::Closed : Error::Timeout, previous};

    // The validated RIFF extent bounds both the frame offset and the addition.
    const uint64_t delta = frame * _frame_bytes;
    const auto result = _source->seek_bytes(_data->offset + delta, operation);
    if (result.error != Error::None)
    {
        _cursor_lost = _cursor_lost || result.cursor != SeekCursor::Unchanged;
        return {result.error, _cursor_lost ? SeekCursor::Lost : SeekCursor::Unchanged};
    }
    if (result.cursor != SeekCursor::Positioned)
    {
        _cursor_lost = true;
        return {Error::Source, SeekCursor::Lost};
    }
    _cursor_lost = false;
    _stage = Stage::Pcm;
    _container_left = _data->tail;
    _data_left = _data->bytes - delta;
    _skip = _data->bytes % 2;
    _metadata = _data->metadata;
    _chunks = _data->chunks;
    _filled = 0;
    _pcm_filled = 0;
    _pcm_terminal.reset();
    return result;
}

Transfer WavDecoder::parse_riff() noexcept
{
    if (!matches_wav(std::span(_header).first(12)))
        return {Flow::Failure, 0, Error::Unsupported};
    const uint64_t size = static_cast<uint32_t>(read_little_endian<u32le_t>(_header.data() + 4));
    if (size < 4)
        return {Flow::Failure, 0, Error::Decode};
    const auto known_size = _source->info().bytes;
    if (known_size && size + 8 > *known_size)
        return {Flow::Failure, 0, Error::Truncated};
    _riff_end = size + 8;
    _container_left = size - 4;
    _stage = Stage::Chunk;
    return {Flow::Data};
}

Transfer WavDecoder::parse_chunk() noexcept
{
    const uint64_t size = static_cast<uint32_t>(read_little_endian<u32le_t>(_header.data() + 4));
    const uint64_t padded = size + (size % 2);
    if (padded > _container_left - 8)
        return {Flow::Failure, 0, Error::Decode};
    _container_left -= 8 + padded;
    _skip = padded;
    if (std::memcmp(_header.data(), "data", 4) == 0)
    {
        if (_data || _frame_bytes == 0 || size % _frame_bytes != 0)
            return {Flow::Failure, 0, Error::Decode};
        _data = DataChunk{_riff_end - _container_left - padded, size, _container_left,
                          _metadata, _chunks};
        _data_left = size;
        _skip = padded - size;
        _stage = Stage::Pcm;
        return {Flow::Data};
    }

    if (padded > max_metadata_bytes - _metadata)
        return {Flow::Failure, 0, Error::Unsupported};
    _metadata += padded;
    if (std::memcmp(_header.data(), "fmt ", 4) == 0)
    {
        if (_frame_bytes != 0 || size < 16)
            return {Flow::Failure, 0, Error::Decode};
        _skip -= 16;
        _stage = Stage::Format;
    }
    else
        _stage = Stage::Skip;
    return {Flow::Data};
}

Transfer WavDecoder::parse_format() noexcept
{
    const uint16_t encoding = read_little_endian<u16le_t>(_header.data());
    const uint16_t channels = read_little_endian<u16le_t>(_header.data() + 2);
    const uint32_t rate = read_little_endian<u32le_t>(_header.data() + 4);
    const uint32_t byte_rate = read_little_endian<u32le_t>(_header.data() + 8);
    const uint16_t alignment = read_little_endian<u16le_t>(_header.data() + 12);
    const uint16_t bits = read_little_endian<u16le_t>(_header.data() + 14);
    if (encoding != 1 || channels == 0 || channels > 2 || (bits != 8 && bits != 16))
        return {Flow::Failure, 0, Error::Unsupported};
    const size_t frame_bytes = channels * (bits / 8);
    if (!rate || alignment != frame_bytes || byte_rate != uint64_t{rate} * frame_bytes)
        return {Flow::Failure, 0, Error::Decode};
    _format = {rate, channels};
    _frame_bytes = frame_bytes;
    _bits = bits;
    _stage = Stage::Skip;
    return {Flow::Data};
}

Transfer WavDecoder::scan(const Operation &operation) noexcept
{
    while (_stage != Stage::Pcm && _stage != Stage::End)
    {
        if (_stage == Stage::Skip)
        {
            const auto result = detail::skip_bytes(*_source, _skip, operation);
            if (result.flow != Flow::Data)
                return result;
            _stage = Stage::Chunk;
        }
        if (_stage == Stage::Chunk && _container_left == 0)
        {
            if (!_data)
                return {Flow::Failure, 0, Error::Decode};
            _stage = Stage::End;
            break;
        }
        if (_stage == Stage::Chunk && (_container_left < 8 || _chunks == max_chunks))
            return {Flow::Failure, 0, _container_left < 8 ? Error::Decode : Error::Unsupported};

        const size_t size = _stage == Stage::Riff ? 12 : (_stage == Stage::Chunk ? 8 : 16);
        const auto result = detail::read_exact(*_source, std::span(_header).first(size), _filled,
                                               operation);
        if (result.flow != Flow::Data)
            return detail::require_bytes(result);
        _filled = 0;
        if (_stage == Stage::Chunk)
            ++_chunks;
        const auto parsed = _stage == Stage::Riff ? parse_riff()
                           : _stage == Stage::Chunk ? parse_chunk() : parse_format();
        if (parsed.flow != Flow::Data)
            return parsed;
    }
    return {Flow::Data};
}

Transfer WavDecoder::read(PcmBuffer output, const Operation &operation) noexcept
{
    const auto status = detail::operation_status(operation);
    if (status.flow != Flow::Data)
        return status;
    if (_cursor_lost)
        return {Flow::Failure, 0, Error::Source};
    if (!_data || output.format != _format || output.samples.size() < _format.channels)
        return {Flow::Failure, 0, Error::Invalid};
    if (_data_left)
        return read_pcm(output, operation);
    if (_stage == Stage::Pcm)
        _stage = Stage::Skip;
    const auto result = scan(operation);
    if (result.flow != Flow::Data)
        return result;
    return {Flow::End, 0, Error::None, {}, MediaIntegrity::FramingComplete};
}

Transfer WavDecoder::read_pcm(PcmBuffer output, const Operation &operation) noexcept
{
    const size_t capacity_frames = output.samples.size() / _format.channels;
    const size_t wanted = static_cast<size_t>(std::min<uint64_t>(
        _data_left, std::min(capacity_frames, _pcm.size() / _frame_bytes) * _frame_bytes));
    const auto result = _pcm_terminal ? *_pcm_terminal
        : detail::read_exact(*_source, std::span(_pcm).first(wanted), _pcm_filled, operation);
    if (result.flow == Flow::Cancelled)
        return result;
    if (result.flow == Flow::End || result.flow == Flow::Failure)
        _pcm_terminal = detail::require_bytes(result);

    const size_t frames = std::min(capacity_frames, _pcm_filled / _frame_bytes);
    if (frames == 0)
        return _pcm_terminal.value_or(result);
    const size_t bytes_per_sample = _bits / 8;
    for (size_t index = 0; index < frames * _format.channels; ++index)
    {
        const auto *sample = _pcm.data() + index * bytes_per_sample;
        output.samples[index] = _bits == 8
            ? static_cast<int16_t>((static_cast<int>(*sample) - 128) * 256)
            : std::bit_cast<int16_t>(static_cast<uint16_t>(read_little_endian<u16le_t>(sample)));
    }
    const size_t bytes = frames * _frame_bytes;
    _pcm_filled -= bytes;
    _data_left -= bytes;
    std::memmove(_pcm.data(), _pcm.data() + bytes, _pcm_filled);
    return {Flow::Data, frames};
}
} // namespace audio
