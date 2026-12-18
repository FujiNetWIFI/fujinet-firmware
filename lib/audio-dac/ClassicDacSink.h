#ifndef FUJINET_CLASSIC_DAC_SINK_H
#define FUJINET_CLASSIC_DAC_SINK_H

#include "../audio/AudioSink.h"
#include <memory>
#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#else
#include <mutex>
#endif

namespace audio
{
class ClassicDacSink;

class ClassicDacDriver
{
public:
    virtual bool accepts_timed_format(Format, Format) const noexcept { return true; }
    virtual ~ClassicDacDriver() = default;
    // Once start has been attempted, stop must also handle partial initialization.
    virtual Error start(ClassicDacSink &sink, uint32_t requested, uint32_t &effective) noexcept = 0;
    virtual Error stop() noexcept = 0;
    virtual bool reboot_required() const noexcept { return false; }
#ifndef ESP_PLATFORM
    virtual void before_timed_commit() noexcept {}
#endif
};

enum class DacFault : uint32_t
{
    None,
    Descriptor,
    Timing
};

#ifdef UNIT_TESTS
enum class Silence : uint32_t { Idle, Startup, Playback, Paused, Tail, Fault, Count };
enum class StaleProbe : uint8_t { Idle, Armed, Rejected, Unverified };

struct StaleEvidence
{
    uint64_t offered_revision = 0;
    uint64_t guard_revision = 0;
    uint64_t offered_slot = 0;
    uint64_t retry_revision = 0;
    uint64_t retry_slot = 0;
    uint32_t offered_frames = 0;
    uint32_t rejected_frames = 0;
    uint32_t retry_frames = 0;
    uint32_t matching_retry_frames = 0;
};
#endif

struct ClassicDacStats
{
    uint32_t accepted = 0;
    uint32_t backpressure = 0;
    uint32_t midpoint_frames = 0;
    uint32_t short_refills = 0;
    uint64_t completions = 0;
    Tick elapsed_us = 0;
    uint32_t queued = 0;
    uint32_t peak_queued = 0;
    DacFault discontinuity = DacFault::None;
    uint32_t discontinuities = 0;
    bool reboot_required = false;
    bool open = false;
    bool progress_coherent = false;
    uint64_t publication = 0;
    uint64_t append_slot = 0;
    uint64_t first_timed_slot = 0;
    uint64_t last_timed_slot = 0;
    uint64_t timed_frames = 0;
    uint64_t timed_padding = 0;
    unsigned stale_offers = 0;
    PresentationWindow first_timed_window{};
    Tick first_timed_commit = 0;
#ifndef ESP_PLATFORM
    uint32_t digital_digest = 0;
    uint64_t digital_first_slot = 0;
    uint32_t first_digital_sample = 0;
#endif
#ifdef UNIT_TESTS
    std::array<uint32_t, static_cast<size_t>(Silence::Count)> padding{};
    StaleProbe stale_probe = StaleProbe::Idle;
    StaleEvidence stale_evidence;
#endif
};

class ClassicDacSink final : public Sink
{
public:
    static constexpr uint32_t descriptors = 4;
    static constexpr uint32_t descriptor_frames = 128;
    static constexpr uint32_t queue_frames = 1024;
    static constexpr uint32_t priming_frames = 512;
    static constexpr uint32_t dma_bytes = descriptors * descriptor_frames * sizeof(uint16_t);
    static constexpr uint32_t default_rate = 32000;
    static constexpr Format timed_sd_format{22050, 1};

    enum class TimedSpeech { Disabled, Enabled };
    explicit ClassicDacSink(std::unique_ptr<ClassicDacDriver> driver,
                            TimedSpeech speech = TimedSpeech::Disabled) noexcept;
    ~ClassicDacSink() override;
    static bool supports_rate(uint32_t rate) noexcept;
    SinkOpen open(Format format, const Operation &operation) noexcept override;
    SinkWrite write(ConstPcmBuffer input, const Operation &operation) noexcept override;
    SinkPresentation presentation() noexcept override;
    bool accepts_timed_format(Format native, Format output) const noexcept override
    {
        return _driver && _driver->accepts_timed_format(native, output);
    }
    bool supports_timed_output() const noexcept override { return true; }
    bool supports_timed_speech() const noexcept override { return _timed_speech == TimedSpeech::Enabled; }
    OutputClock output_clock() noexcept override;
    SinkWrite write_timed(ConstPcmBuffer input, const OutputClock &offer,
                          const Operation &operation) noexcept override;
#ifdef UNIT_TESTS
    void probe_next_timed_offer() noexcept { _timed_stats.stale_probe = StaleProbe::Armed; }
    void inject_timing_fault() noexcept { _inject_timing.store(true, std::memory_order_release); }
#endif
    void prime_tail() noexcept override;
    Error fault() const noexcept override;
#ifdef UNIT_TESTS
    void observe_silence(Silence phase) noexcept;
#endif
    SinkClose close(const Operation &operation) noexcept override;
    ClassicDacStats stats() const noexcept;

    // Called at DMA EOF. Storage, including the queue, must be internal on ESP.
    DacFault refill(volatile uint16_t *destination, uint32_t frames, Tick now_us) noexcept;
    static void operator delete(void *pointer) noexcept;

private:
    const TimedSpeech _timed_speech;
    friend struct ClassicDacTestAccess;
    SinkWrite check_write(ConstPcmBuffer input, const Operation &operation) const noexcept;
    void stage_pcm(ConstPcmBuffer input, uint32_t written, size_t frames) noexcept;
    DacFault observe_eof(volatile uint16_t *destination, uint32_t frames, Tick now) noexcept;

    std::unique_ptr<ClassicDacDriver> _driver;
    Format _format;
    bool _driver_claimed = false;
    bool _running = false;
    uint32_t _backpressure = 0;
    uint32_t _peak_queued = 0;
    // Queue entries above 255 represent scheduled midpoint padding.
    std::array<uint16_t, queue_frames> _queue;
#ifdef ESP_PLATFORM
    portMUX_TYPE _commit_lock = portMUX_INITIALIZER_UNLOCKED;
    int _core = -1;
#else
    std::mutex _commit_lock;
#endif
    std::atomic<uint32_t> _slot_written{0};
    std::atomic<uint32_t> _slot_read{0};
    std::atomic<uint32_t> _eof_low{0};
    std::atomic<uint32_t> _eof_high{0};
    std::atomic<bool> _timed_priming{false};
#ifndef ESP_PLATFORM
    std::atomic<uint32_t> _digital_digest{0};
    std::atomic<uint32_t> _digital_low{0};
    std::atomic<uint32_t> _digital_high{0};
    std::atomic<uint32_t> _digital_first{256};
#endif
    uint64_t _opening = 0;
    ClassicDacStats _timed_stats;
#ifdef UNIT_TESTS
    std::atomic<bool> _inject_timing{false};
    uint8_t _stale_sample = 0;
#endif
    std::atomic<uint32_t> _written{0};
    std::atomic<uint32_t> _read{0};
    std::atomic<uint32_t> _callbacks{0};
    std::atomic<uint32_t> _callbacks_high{0};
    std::atomic<uint32_t> _midpoint_frames{0};
    std::atomic<uint32_t> _short_refills{0};
    std::atomic<uint32_t> _snapshot{0};
    std::atomic<uint32_t> _elapsed_low{0};
    std::atomic<uint32_t> _elapsed_high{0};
    std::atomic<uint32_t> _settled_end{0};
    std::atomic<uint32_t> _earliest_low{0};
    std::atomic<uint32_t> _earliest_high{0};
    std::atomic<uint32_t> _latest_low{0};
    std::atomic<uint32_t> _latest_high{0};
    std::atomic<DacFault> _fault{DacFault::None};
    std::atomic<uint32_t> _discontinuities{0};
#ifdef UNIT_TESTS
    std::atomic<Silence> _silence{Silence::Startup};
    std::atomic<uint32_t> _padding[static_cast<size_t>(Silence::Count)]{};
#endif
    std::atomic<uint32_t> _flush{0};
    volatile uint16_t *_buffers[descriptors]{};
    uint32_t _loaded_end[descriptors]{};
    uint32_t _completed_end = 0;
    Tick _completed_earliest = 0;
    uint32_t _expected = 0;
    uint32_t _learned = 0;
    uint32_t _max_eof_gap = 0;
    Tick _first_eof = 0;
    bool _saw_eof = false;
    Tick _previous_eof = 0;
    bool _playing = false;
    uint64_t _accepted = 0;
    SinkPresentation _presentation;
    bool _observation_frozen = false;
    SinkClose _close_result = SinkClose::Quiet;
};

std::unique_ptr<ClassicDacSink> make_classic_dac_sink(int gpio) noexcept;
} // namespace audio
#endif
