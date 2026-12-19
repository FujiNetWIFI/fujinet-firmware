#include "AudioMp3Decoder.h"

#include <algorithm>
#include <cstring>
#include <new>

#include "AudioByteReader.h"
#include "AudioMp3Library.h"

#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

namespace audio
{
namespace
{
constexpr size_t max_frame_bytes = 1441;
constexpr uint64_t max_id3_bytes = 64 * 1024;
constexpr size_t mp3_stack_bytes = 16 * 1024;
constexpr std::array<std::string_view, 2> mime_types{"audio/mpeg", "audio/mp3"};

struct FrameHeader
{
    Format format;
    size_t bytes = 0;
};

FrameHeader parse_frame_header(std::span<const uint8_t> bytes) noexcept
{
    if (bytes.size() < 4 || bytes[0] != 0xff || (bytes[1] & 0xe0) != 0xe0 ||
        (bytes[1] & 6) != 2 || (bytes[3] & 3) == 2)
        return {};
    const unsigned version = (bytes[1] >> 3) & 3;
    const unsigned bitrate = bytes[2] >> 4;
    const unsigned rate_index = (bytes[2] >> 2) & 3;
    if (version == 1 || bitrate == 0 || bitrate == 15 || rate_index == 3)
        return {};

    constexpr std::array rates{44100u, 48000u, 32000u};
    constexpr std::array mpeg1{0u, 32u, 40u, 48u, 56u, 64u, 80u, 96u,
                               112u, 128u, 160u, 192u, 224u, 256u, 320u};
    constexpr std::array mpeg2{0u, 8u, 16u, 24u, 32u, 40u, 48u, 56u,
                               64u, 80u, 96u, 112u, 128u, 144u, 160u};
    const bool full_rate = version == 3;
    const auto rate = rates[rate_index] / (version == 0 ? 4 : (full_rate ? 1 : 2));
    const auto channels = static_cast<uint16_t>((bytes[3] & 0xc0) == 0xc0 ? 1 : 2);
    const auto length = (full_rate ? 144000 * mpeg1[bitrate] : 72000 * mpeg2[bitrate]) /
                        rate + ((bytes[2] >> 1) & 1);
    const auto side_info = full_rate ? (channels == 1 ? 17u : 32u)
                                    : (channels == 1 ? 9u : 17u);
    if (length < 4 + side_info + ((bytes[1] & 1) ? 0u : 2u) || length > max_frame_bytes)
        return {};
    return {{rate, channels}, length};
}

bool matches_mp3(std::span<const uint8_t> prefix) noexcept
{
    return (prefix.size() >= 3 && std::memcmp(prefix.data(), "ID3", 3) == 0) ||
           parse_frame_header(prefix).bytes != 0;
}

class alignas(std::max_align_t) Mp3Decoder final : public Decoder
{
public:
    static size_t storage_bytes() noexcept { return sizeof(Mp3Decoder) + audio_mp3_state_bytes(); }

    static std::unique_ptr<Decoder> make(const void *) noexcept
    {
#ifdef ESP_PLATFORM
        auto *storage = heap_caps_aligned_alloc(alignof(Mp3Decoder), storage_bytes(),
                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
#else
        auto *storage = ::operator new(storage_bytes(), std::nothrow);
#endif
        if (!storage)
            return {};
        std::unique_ptr<Mp3Decoder> decoder(::new (storage) Mp3Decoder);
        audio_mp3_init(decoder->codec_state());
        return decoder;
    }

    static void operator delete(void *storage) noexcept
    {
#ifdef ESP_PLATFORM
        heap_caps_free(storage);
#else
        ::operator delete(storage);
#endif
    }

    void bind(ByteSource &source) noexcept override { _source = &source; }

    ProducerOpen open(std::string_view, const Operation &operation) noexcept override
    {
        if (!_source)
            return {Error::Invalid, {}, {}};
        const auto result = load_frame(operation);
        if (result.flow != Flow::Data)
            return detail::opening_result(result);
        return {Error::None, _format, {}};
    }

    Transfer read(PcmBuffer output, const Operation &operation) noexcept override
    {
        if (!_format.rate || output.format != _format || output.samples.size() < _format.channels)
            return {Flow::Failure, 0, Error::Invalid};
        if (_next_frame == _frames)
        {
            const auto result = load_frame(operation);
            if (result.flow != Flow::Data)
                return result;
        }
        const auto status = detail::operation_status(operation);
        if (status.flow != Flow::Data)
            return status;
        const size_t count = std::min(_frames - _next_frame,
                                      output.samples.size() / _format.channels);
        std::copy_n(_pcm.data() + _next_frame * _format.channels, count * _format.channels,
                    output.samples.begin());
        _next_frame += count;
        return {Flow::Data, count};
    }

private:
    enum class Stage
    {
        Header,
        Id3Header,
        Id3Body,
        Id3Footer,
        Frame,
        Tag,
        End
    };

    Error parse_id3() noexcept
    {
        const auto version = _input[3];
        if (version < 2 || version > 4 || _input[4] == 0xff)
            return Error::Unsupported;
        const uint8_t allowed = version == 2 ? 0xc0 : (version == 3 ? 0xe0 : 0xf0);
        if ((_input[5] & ~allowed) != 0)
            return Error::Decode;
        uint32_t length = 0;
        for (const auto digit : std::span(_input).subspan(6, 4))
        {
            if (digit & 0x80)
                return Error::Decode;
            length = length * 128 + digit;
        }
        if (length > max_id3_bytes)
            return Error::Unsupported;
        _skip = length;
        _footer = (_input[5] & 0x10) != 0;
        _filled = 0;
        _stage = Stage::Id3Body;
        return Error::None;
    }

    Error parse_header() noexcept
    {
        if (_consumed == 4 && std::memcmp(_input.data(), "ID3", 3) == 0)
        {
            _stage = Stage::Id3Header;
            return Error::None;
        }
        if (_format.rate && std::memcmp(_input.data(), "TAG", 3) == 0)
        {
            _skip = 128 - 4;
            _filled = 0;
            _stage = Stage::Tag;
            return Error::None;
        }
        _header = parse_frame_header(std::span(_input).first(4));
        if (_header.bytes == 0)
            return Error::Decode;
        if (_format.rate && _header.format != _format)
            return Error::Unsupported;
        _stage = Stage::Frame;
        return Error::None;
    }

    Transfer decode_frame() noexcept
    {
        const auto frame = audio_mp3_decode(codec_state(), _input.data(),
                                            static_cast<int>(_header.bytes), _pcm.data());
        if (frame.consumed != static_cast<int>(_header.bytes) || frame.layer != 3 ||
            frame.channels != _header.format.channels ||
            frame.rate != static_cast<int>(_header.format.rate) ||
            frame.frames <= 0 || frame.frames > AUDIO_MP3_MAX_FRAMES)
            return {Flow::Failure, 0, Error::Decode};
        _format = _header.format;
        _frames = static_cast<size_t>(frame.frames);
        _next_frame = 0;
        _stage = Stage::Header;
        _filled = 0;
        return {Flow::Data};
    }

    Transfer skip_tag(const Operation &operation) noexcept
    {
        const auto before = _skip;
        const auto result = detail::skip_bytes(*_source, _skip, operation);
        if (before - _skip > UINT64_MAX - _consumed)
            return {Flow::Failure, 0, Error::Decode};
        _consumed += before - _skip;
        if (result.flow == Flow::Data)
            _stage = _stage == Stage::Tag ? Stage::End
                                         : (_footer ? Stage::Id3Footer : Stage::Header);
        return result;
    }

    Transfer load_frame(const Operation &operation) noexcept;

    ByteSource *_source = nullptr;
    Format _format;
    FrameHeader _header;
    Stage _stage = Stage::Header;
    uint64_t _skip = 0;
    uint64_t _consumed = 0;
    bool _footer = false;
    size_t _filled = 0;
    size_t _frames = 0;
    size_t _next_frame = 0;
    std::optional<Transfer> _terminal;
    void *codec_state() noexcept
    {
        return reinterpret_cast<uint8_t *>(this) + sizeof(Mp3Decoder);
    }
    std::array<uint8_t, max_frame_bytes> _input{};
    std::array<int16_t, AUDIO_MP3_MAX_FRAMES * 2> _pcm{};
};

Transfer Mp3Decoder::load_frame(const Operation &operation) noexcept
{
    if (_terminal)
        return *_terminal;
    for (;;)
    {
        if (_stage == Stage::Id3Body || _stage == Stage::Tag)
        {
            const auto skipped = skip_tag(operation);
            if (skipped.flow != Flow::Data)
                return skipped;
        }

        std::span<uint8_t> bytes = _input;
        if (_stage == Stage::Id3Footer)
            bytes = bytes.subspan(10, 10);
        else
        {
            const size_t size = _stage == Stage::Header ? 4 : _stage == Stage::Id3Header ? 10
                              : _stage == Stage::End ? 1 : _header.bytes;
            bytes = bytes.first(size);
        }
        const auto before = _filled;
        auto result = detail::read_exact(*_source, bytes, _filled, operation);
        const auto consumed = _filled - before;
        if (consumed > UINT64_MAX - _consumed)
            return {Flow::Failure, 0, Error::Decode};
        _consumed += consumed;
        if (result.flow == Flow::End)
        {
            const auto length = _source->info().bytes;
            if (!_format.rate || _filled != 0 || (length && _consumed < *length) ||
                (_stage != Stage::Header && _stage != Stage::End))
                result = detail::require_bytes(result);
            else if (length && _consumed > *length)
                result = {Flow::Failure, 0, Error::Source};
            _terminal = result;
        }
        if (result.flow != Flow::Data)
            return result;

        switch (_stage)
        {
        case Stage::Header:
        {
            const auto error = parse_header();
            if (error != Error::None)
                return {Flow::Failure, 0, error};
            break;
        }
        case Stage::Id3Header:
        {
            const auto error = parse_id3();
            if (error != Error::None)
                return {Flow::Failure, 0, error};
            break;
        }
        case Stage::Id3Footer:
            if (std::memcmp(bytes.data(), "3DI", 3) != 0 ||
                std::memcmp(bytes.data() + 3, _input.data() + 3, 7) != 0)
                return {Flow::Failure, 0, Error::Decode};
            _filled = 0;
            _stage = Stage::Header;
            break;
        case Stage::Frame:
            return decode_frame();
        default:
            return {Flow::Failure, 0, Error::Decode};
        }
    }
}
} // namespace

CodecAdapter mp3_codec() noexcept
{
    const auto storage = static_cast<uint32_t>(Mp3Decoder::storage_bytes());
    return {{0, 1, storage, 0, 0, 8}, Mp3Decoder::make, nullptr, matches_mp3,
            ".mp3", mime_types, SeekCapability::Sequential, mp3_stack_bytes};
}
} // namespace audio
