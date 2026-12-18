#ifndef FUJINET_AUDIO_WAV_DECODER_H
#define FUJINET_AUDIO_WAV_DECODER_H

#include "AudioService.h"

namespace audio
{
CodecAdapter wav_codec() noexcept;

class WavDecoder final : public Decoder
{
public:
    void bind(ByteSource &source) noexcept override { _source = &source; }
    ProducerOpen open(std::string_view locator, const Operation &operation) noexcept override;
    Transfer read(PcmBuffer output, const Operation &operation) noexcept override;
    SeekResult seek_frames(uint64_t frame, const Operation &operation) noexcept override;

private:
    enum class Stage
    {
        Riff,
        Chunk,
        Format,
        Skip,
        Pcm,
        End
    };

    struct DataChunk
    {
        uint64_t offset;
        uint64_t bytes;
        uint64_t tail;
        uint64_t metadata;
        size_t chunks;
    };

    Transfer scan(const Operation &operation) noexcept;
    Transfer parse_riff() noexcept;
    Transfer parse_chunk() noexcept;
    Transfer parse_format() noexcept;
    Transfer read_pcm(PcmBuffer output, const Operation &operation) noexcept;

    ByteSource *_source = nullptr;
    Stage _stage = Stage::Riff;
    Format _format;
    uint16_t _bits = 0;
    size_t _frame_bytes = 0;
    uint64_t _riff_end = 0;
    uint64_t _container_left = 0;
    uint64_t _skip = 0;
    uint64_t _data_left = 0;
    uint64_t _metadata = 0;
    size_t _chunks = 0;
    std::optional<DataChunk> _data;
    bool _cursor_lost = false;
    std::array<uint8_t, 16> _header{};
    size_t _filled = 0;
    std::array<uint8_t, max_block_samples * sizeof(int16_t)> _pcm{};
    size_t _pcm_filled = 0;
    std::optional<Transfer> _pcm_terminal;
};
} // namespace audio
#endif
