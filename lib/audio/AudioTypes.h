#ifndef FUJINET_AUDIO_TYPES_H
#define FUJINET_AUDIO_TYPES_H

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace audio
{
using Tick = uint64_t; // Monotonic microseconds.
constexpr Tick ticks_per_second = 1000000;
constexpr size_t max_clients = 8;
constexpr size_t max_workers = 8;
constexpr size_t max_request_bytes = 256;
constexpr size_t max_block_samples = 512;
constexpr size_t max_codecs = 8;
constexpr size_t codec_probe_bytes = 12;
constexpr size_t max_mime_bytes = 64;

enum class Error
{
    None,
    Invalid,
    Unauthorized,
    Stale,
    Busy,
    Capacity,
    Closed,
    Allocation,
    Worker,
    Open,
    Decode,
    Source,
    Timeout,
    Truncated,
    Output,
    Unsupported
};

enum class EndEvidence
{
    LengthSatisfied,
    FramingComplete,
    CloseDelimited
};
enum class MediaIntegrity
{
    Unknown,
    FramingComplete
};
enum class StreamUse
{
    Finite,
    Live
};
enum class SeekCapability
{
    Sequential,
    RandomAccess
};
enum class SeekCursor
{
    Unchanged,
    Positioned,
    Lost
};

struct SeekResult
{
    Error error = Error::Unsupported;
    SeekCursor cursor = SeekCursor::Unchanged;
};

enum class ChannelMap
{
    Preserve,
    DuplicateMono,
    AverageStereo,
    Left,
    Right,
    Mono
};
enum class LaneClass
{
    Media,
    Speech
};


struct Gain
{
    static constexpr uint16_t unity = 1000;
    uint16_t permille = unity;
};

enum class SampleEncoding
{
    Signed16
};

struct Format
{
    uint32_t rate = 0;
    uint16_t channels = 0;
    SampleEncoding encoding = SampleEncoding::Signed16;

    bool operator==(const Format &) const = default;
};

struct Resources
{
    uint32_t workers = 0;
    uint32_t decoders = 0;
    uint32_t psram = 0;
    uint32_t internal = 0;
    uint32_t dma = 0;
    uint32_t cpu = 0;
};

struct Capacity
{
    uint16_t sessions = 0;
    Resources resources;
};

struct Config
{
    Capacity media;
    Capacity speech;
    Tick startup_timeout = 0;
    Tick read_timeout = 0;
    Tick retire_timeout = 0;
    Tick sink_timeout = 0;
    Format output;
    uint16_t block_frames = 0;
    size_t standing_internal_budget = 0;
    Gain master_gain;
    Tick prebuffer = 30000;
    Tick speech_prebuffer = 0;
    size_t standing_psram_budget = 0;

    Tick prebuffer_for(LaneClass lane) const noexcept
    {
        return lane == LaneClass::Speech && speech_prebuffer ? speech_prebuffer : prebuffer;
    }
};

class Clock
{
public:
    virtual ~Clock() = default;
    virtual Tick now() const noexcept = 0;
};

struct Operation
{
    const Clock &clock;
    const std::atomic<bool> &cancel;
    Tick deadline;

    bool cancelled() const noexcept { return cancel.load(); }
    bool expired() const noexcept { return clock.now() >= deadline; }
};

enum class Flow
{
    Data,
    WouldBlock,
    End,
    Cancelled,
    Failure
};

struct Transfer
{
    Flow flow;
    size_t count = 0;
    Error error = Error::None;
    std::optional<EndEvidence> evidence;
    MediaIntegrity integrity = MediaIntegrity::Unknown;
};

// Sample spans contain interleaved, complete frames in the stated format.
struct PcmBuffer
{
    Format format;
    std::span<int16_t> samples;
};

struct ConstPcmBuffer
{
    Format format;
    std::span<const int16_t> samples;
};

enum class State
{
    Accepted,
    Opening,
    Ready,
    Running,
    Buffering,
    Paused,
    Terminal
};
enum class Terminal
{
    Completed,
    LiveDisconnected,
    Stopped,
    Replaced,
    Seeked,
    Superseded,
    Revoked,
    Shutdown,
    Failed,
    RetirementDeadline,
    Preempted
};
enum class Cleanup
{
    Released,
    Held,
    Quarantined
};

enum class PresentationQuality : uint8_t
{
    Unknown,
    Exact,
    Estimated
};

enum class FenceResult : uint8_t
{
    Unavailable,
    Pending,
    Presented,
    Invalidated,
    OutputError,
    Cancelled,
    TimedOut
};

enum class FenceRequirement : uint8_t
{
    Exact,
    AllowEstimate
};

struct PresentationWindow
{
    Tick earliest;
    Tick latest;
    bool operator==(const PresentationWindow &) const = default;
};

struct SessionPresentation
{
    uint64_t epoch = 0;
    uint64_t submitted_end = 0;
    uint64_t presented_end = 0;
    uint64_t presented_frames = 0;
    std::optional<PresentationWindow> time;
    Tick observed_at = 0;
    FenceResult tail = FenceResult::Unavailable;
    PresentationQuality quality = PresentationQuality::Unknown;
};

struct Status
{
    State state = State::Accepted;
    Cleanup cleanup = Cleanup::Released;
    std::optional<Terminal> terminal;
    Error error = Error::None;
    std::optional<EndEvidence> evidence;
    uint64_t submitted_frames = 0;
    MediaIntegrity integrity = MediaIntegrity::Unknown;
    Format native_format;
    std::optional<uint64_t> length_frames;
    SeekCapability seek = SeekCapability::Sequential;
    Gain gain;
    uint64_t produced_frames = 0;
    size_t queued_frames = 0;
    uint64_t native_start_frame = 0;
    SessionPresentation presentation;
    uint64_t skipped_frames = 0;
};

enum class Shutdown
{
    Open,
    Closing,
    Quarantined,
    Complete
};
} // namespace audio
#endif
