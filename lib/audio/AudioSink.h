#ifndef FUJINET_AUDIO_SINK_H
#define FUJINET_AUDIO_SINK_H

#include "AudioTypes.h"

namespace audio
{
struct SinkOpen
{
    Error error;
    Format format;
};

enum class WriteKind
{
    Progress,
    WouldBlock,
    Failure
};
struct SinkWrite
{
    size_t frames;
    WriteKind kind;
    Error error = Error::None;
};

enum class SinkClose
{
    Quiet,
    Pending,
    Failure,
    Discarded,
    TimedOut
};

struct SinkPresentation
{
    PresentationQuality quality = PresentationQuality::Unknown;
    // PCM staged for the device, including frames still in its hardware pipeline.
    uint64_t device_end = 0;
    uint64_t presented_end = 0;
    // Monotonic interval for the final frame of presented_end.
    std::optional<PresentationWindow> time;
    Error error = Error::None;
};

// Frame coordinates are physical slot indices within the open route, including padding.
// A next slot can have a whole-microsecond timestamp shared by another slot.
struct OutputClock
{
    PresentationQuality quality = PresentationQuality::Unknown;
    uint64_t elapsed_frames = 0;
    Tick observed_at = 0;
    uint64_t next_frame = 0;
    PresentationWindow next_time{};
    size_t contiguous = 0;
    // A sink with reserved padding can append PCM after a prefix of silent slots.
    size_t padding_capacity = 0;
    size_t padding = 0;
    uint64_t revision = 0;
    // Guard ordinary PCM in a scheduled gap without crediting it to timed PCM.
    bool compatible_prefix = false;
};

class Sink
{
public:
    virtual ~Sink() = default;
    virtual SinkOpen open(Format requested, const Operation &operation) noexcept = 0;
    virtual SinkWrite write(ConstPcmBuffer input, const Operation &operation) noexcept = 0;
    // Cursors start at zero on open. The coordinator reads the epoch's quality before writing.
    virtual SinkPresentation presentation() noexcept { return {.error = fault()}; }
    // Forecast refinements for the same slot must overlap. On discontinuity, report
    // a sink fault and quiesce so a new open can establish a new route epoch.
    // Reject stale timed offers with WouldBlock before accepting any data.
    virtual bool supports_timed_output() const noexcept { return false; }
    virtual bool accepts_timed_format(Format, Format) const noexcept { return true; }
    virtual bool supports_timed_speech() const noexcept { return true; }
    virtual OutputClock output_clock() noexcept { return {}; }
    virtual SinkWrite write_timed(ConstPcmBuffer, const OutputClock &,
                                  const Operation &) noexcept
    {
        return {0, WriteKind::Failure, Error::Unsupported};
    }
    virtual void prime_tail() noexcept {}
    virtual Error fault() const noexcept { return Error::None; }
    // Quiet, Discarded and TimedOut confirm callback quiescence.
    virtual SinkClose close(const Operation &operation) noexcept = 0;
};
} // namespace audio
#endif
