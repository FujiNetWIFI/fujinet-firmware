#ifndef FUJINET_AUDIO_JOB_H
#define FUJINET_AUDIO_JOB_H

#include "AudioMutex.h"
#include "AudioMixer.h"
#include "AudioPCMConverter.h"
#include "AudioService.h"

namespace audio::detail
{
Tick deadline_after(const Clock &clock, Tick interval) noexcept;

struct Intent
{
    uint64_t generation = 0;
    std::array<char, max_request_bytes> locator{};
    size_t size = 0;
    StreamUse use = StreamUse::Finite;
    ChannelMap channels = ChannelMap::Preserve;
    Gain gain;
    std::optional<uint64_t> start_frame;
    Resources cost;
    size_t stack_bytes = 0;
    size_t worker = max_workers;
    bool timed = false;
    MakeSource source = nullptr;
    std::span<const CodecAdapter> codecs;
    std::array<char, max_mime_bytes> mime{};
    size_t mime_size = 0;
    bool automatic = false;
    MakeProducer producer = nullptr;
    const void *source_context = nullptr;
    const void *pcm_context = nullptr;
};

struct Outcome
{
    Terminal reason = Terminal::Failed;
    Error error = Error::None;
    std::optional<EndEvidence> evidence;
    MediaIntegrity integrity = MediaIntegrity::Unknown;
};

struct Job final : Work
{
    struct Sync
    {
        Mutex exchange;
        std::atomic<bool> cancelled{false};
        std::atomic<State> progress{State::Opening};
    };

    Intent intent;
    const Clock *clock = nullptr;
    const Config *config = nullptr;
    Format format;
    size_t lane = max_clients;
    uint64_t invocation = 0;
    Status status;
    Mixer::Ramp gain_ramp;
    std::optional<Outcome> retirement;
    Tick retire_at = 0;
    Tick prime_until = 0;
    size_t prime_frames = 0;
    bool primed = false;

    // Worker handoff and task-only metadata have separate storage.
    ProducerOpen native;
    Outcome outcome;
    Tick finished_at = 0;
    Sync *sync = nullptr;
    int16_t *samples = nullptr;
    size_t capacity_frames = 0;
    size_t ready_frames = 0;
    size_t ready_offset = 0;
    uint64_t produced_frames = 0;
    bool input_ended = false;

    void bind(Sync &storage) noexcept
    {
        sync = &storage;
    }
    void prepare(const Intent &request, size_t owner, const Clock &time,
                 const Config &limits, Format output) noexcept;
    Step step() noexcept override;
    void observe_native() noexcept;

private:
    class ObservedSource final : public ByteSource
    {
    public:
        void reset(ByteSource &source) noexcept;
        Error open(std::string_view locator, const Operation &operation) noexcept override;
        SourceInfo info() const noexcept override { return _source->info(); }
        Transfer read(std::span<uint8_t> bytes, const Operation &operation) noexcept override;
        SeekResult seek_bytes(uint64_t offset, const Operation &operation) noexcept override;
        Transfer probe(const Operation &operation) noexcept;
        std::span<const uint8_t> prefix() const noexcept
        {
            return std::span(_prefix).first(_filled);
        }
        const std::optional<Transfer> &terminal() const noexcept { return _terminal; }

    private:
        ByteSource *_source = nullptr;
        std::optional<Transfer> _terminal;
        std::array<uint8_t, codec_probe_bytes> _prefix{};
        size_t _filled = 0;
        size_t _replayed = 0;
    };

    std::unique_ptr<ByteSource> _source;
    ObservedSource _observed;
    std::unique_ptr<PcmProducer> _producer;
    PCMConverter _converter;
    size_t _write_offset = 0;
    std::optional<Outcome> _input_end;
    bool _ready = false;
    Tick _start_until = 0;
    Tick _read_until = 0;

    Step start() noexcept;
    Transfer create_producer(std::string_view locator, const Operation &operation) noexcept;
    Step end_input(Outcome result) noexcept;
    Step finish(Outcome result) noexcept;
};
} // namespace audio::detail
#endif
