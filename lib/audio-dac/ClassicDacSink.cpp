#include "ClassicDacSink.h"

#include <algorithm>
#include <cstdlib>
#include <new>

#ifdef ESP_PLATFORM
#include <esp_attr.h>
#include <esp_heap_caps.h>
#include <freertos/task.h>
#else
#define IRAM_ATTR
#endif

namespace audio
{
static_assert((ClassicDacSink::queue_frames & (ClassicDacSink::queue_frames - 1)) == 0);
namespace
{
constexpr uint32_t close_flush = 1;
constexpr uint32_t short_tail = 2;
constexpr uint16_t scheduled_midpoint = 256;
constexpr uint64_t revision_epoch = uint64_t{1} << 32;

}

ClassicDacSink::ClassicDacSink(std::unique_ptr<ClassicDacDriver> driver, TimedSpeech speech) noexcept
    : _timed_speech(speech), _driver(std::move(driver))
{
}

ClassicDacSink::~ClassicDacSink()
{
    if (_driver_claimed)
        std::abort();
}

void ClassicDacSink::operator delete(void *pointer) noexcept
{
#ifdef ESP_PLATFORM
    heap_caps_free(pointer);
#else
    ::operator delete(pointer);
#endif
}

bool ClassicDacSink::supports_rate(uint32_t rate) noexcept
{
    return rate == 19608 || rate == 22050 || rate == 32000 || rate == 44100 || rate == 48000;
}

SinkOpen ClassicDacSink::open(Format format, const Operation &operation) noexcept
{
    if (!_driver || _driver_claimed)
        return {Error::Busy, {}};
    if (!supports_rate(format.rate) || format.channels != 1 ||
        format.encoding != SampleEncoding::Signed16)
        return {Error::Unsupported, {}};
    if (operation.cancelled())
        return {Error::Closed, {}};
    if (operation.expired())
        return {Error::Timeout, {}};

    _written = _read = _callbacks = _callbacks_high = _midpoint_frames = _short_refills = 0;
    if (_opening == UINT32_MAX)
        return {Error::Capacity, {}};
    ++_opening;
    _slot_read = _slot_written = _eof_low = _eof_high = 0;
    _timed_priming = false;
#ifndef ESP_PLATFORM
    _digital_digest = _digital_low = _digital_high = 0;
    _digital_first = 256;
#endif
    _timed_stats = {};
#ifdef UNIT_TESTS
    _inject_timing.store(false, std::memory_order_relaxed);
#endif
    _snapshot = _elapsed_low = _elapsed_high = _flush = 0;
    _settled_end = _earliest_low = _earliest_high = _latest_low = _latest_high = 0;
    _completed_end = 0;
    _completed_earliest = 0;
    for (auto &end : _loaded_end)
        end = 0;
    _fault = DacFault::None;
#ifdef UNIT_TESTS
    _silence = Silence::Startup;
    for (auto &padding : _padding)
        padding = 0;
#endif
    _expected = _learned = 0;
    _first_eof = _previous_eof = 0;
    _saw_eof = false;
    _max_eof_gap = descriptor_frames * ticks_per_second * 3 / (format.rate * 2);
    _backpressure = _peak_queued = 0;
    _playing = false;
    _accepted = 0;
    _presentation = {PresentationQuality::Estimated};
    _observation_frozen = false;
    _close_result = SinkClose::Quiet;
#ifdef ESP_PLATFORM
    _core = xPortGetCoreID();
#endif
    _driver_claimed = true;
    const auto error = _driver->start(*this, format.rate, format.rate);
    if (error != Error::None)
        return {error, {}};
    _running = true;
    _format = format;
    if (operation.cancelled())
        return {Error::Closed, {}};
    if (operation.expired())
        return {Error::Timeout, {}};
    return {Error::None, _format};
}

Error ClassicDacSink::fault() const noexcept
{
    return _fault.load(std::memory_order_acquire) == DacFault::None ? Error::None : Error::Output;
}

#ifdef UNIT_TESTS
void ClassicDacSink::observe_silence(Silence phase) noexcept
{
    _silence.store(phase, std::memory_order_relaxed);
}
#endif

SinkWrite ClassicDacSink::check_write(ConstPcmBuffer input, const Operation &operation) const noexcept
{
    if (operation.cancelled())
        return {0, WriteKind::Failure, Error::Closed};
    if (operation.expired())
        return {0, WriteKind::Failure, Error::Timeout};
    if (fault() != Error::None)
        return {0, WriteKind::Failure, Error::Output};
    if (!_running || input.format != _format || input.samples.empty())
        return {0, WriteKind::Failure, Error::Invalid};
#ifdef ESP_PLATFORM
    if (xPortGetCoreID() != _core)
        return {0, WriteKind::Failure, Error::Output};
#endif
    return {0, WriteKind::WouldBlock};
}

void ClassicDacSink::stage_pcm(ConstPcmBuffer input, uint32_t written, size_t frames) noexcept
{
    for (size_t idx = 0; idx < frames; ++idx)
        _queue[(written + idx) & (queue_frames - 1)] =
            static_cast<uint16_t>((int32_t{input.samples[idx]} + 32768) >> 8);
}

SinkWrite ClassicDacSink::write(ConstPcmBuffer input, const Operation &operation) noexcept
{
    const auto check = check_write(input, operation);
    if (check.kind == WriteKind::Failure)
        return check;

    const auto written = _slot_written.load(std::memory_order_relaxed);
    const auto queued = written - _slot_read.load(std::memory_order_acquire);
    const auto frames = std::min<size_t>(queue_frames - queued, input.samples.size());
    if (frames < input.samples.size())
        ++_backpressure;
    if (!frames)
        return {0, WriteKind::WouldBlock};
    stage_pcm(input, written, frames);
    _peak_queued = std::max(_peak_queued, queued + static_cast<uint32_t>(frames));
    _accepted += frames;
    _written.store(static_cast<uint32_t>(_accepted), std::memory_order_release);
    _slot_written.store(written + frames, std::memory_order_release);
    return {frames, WriteKind::Progress};
}

OutputClock ClassicDacSink::output_clock() noexcept
{
    if (!_running || fault() != Error::None)
        return {};
    _timed_priming.store(true, std::memory_order_release);
    for (size_t attempt = 0; attempt < 3; ++attempt)
    {
        const auto sequence = _snapshot.load();
        const auto count = _callbacks.load();
        const auto count_high = _callbacks_high.load();
        const auto low = _eof_low.load();
        const auto high = _eof_high.load();
        const auto read = _slot_read.load();
        const auto discontinuity = _fault.load();
        if ((sequence & 1) || sequence != _snapshot.load())
            continue;
        const auto completed = (uint64_t{count_high} << 32) | count;
        if (completed < descriptors || discontinuity != DacFault::None)
            return {};
        const auto eof = (Tick{high} << 32) | low;
        const auto depth = _slot_written.load() - read;
        const auto elapsed = completed * descriptor_frames;
        // The completed callback has already chosen its replacement. New PCM
        // can first reach the descriptor retired by the following callback.
        const auto lead_frames = descriptors * descriptor_frames + depth;
        const auto lead = (uint64_t{lead_frames} * ticks_per_second) / _format.rate;
        const auto descriptor_us = (uint64_t{descriptor_frames} * ticks_per_second + _format.rate - 1)
                                   / _format.rate;
        const auto center = eof + lead;
        // A callback observes DMA EOF. One descriptor on each side allows for ISR
        // latency and I2S FIFO lead, pending board-specific calibration.
        return {PresentationQuality::Estimated, elapsed, eof, elapsed + lead_frames,
                {center - descriptor_us, center + descriptor_us + 1},
                queue_frames - depth, queue_frames - depth, 0, _opening * revision_epoch + sequence};
    }
    return {};
}

SinkWrite ClassicDacSink::write_timed(ConstPcmBuffer input, const OutputClock &offer,
                                      const Operation &operation) noexcept
{
    const auto check = check_write(input, operation);
    if (check.kind == WriteKind::Failure)
        return check;
    const auto written = _slot_written.load();
    const auto queued = written - _slot_read.load();
    if (offer.quality != PresentationQuality::Estimated || (offer.compatible_prefix && offer.padding) ||
        offer.padding >= queue_frames - queued ||
        offer.padding > offer.padding_capacity)
        return {0, WriteKind::WouldBlock};
    auto frames = std::min<size_t>({queue_frames - queued - offer.padding,
                                 input.samples.size(), offer.contiguous});
    if (!frames)
        return {0, WriteKind::WouldBlock};
#ifdef UNIT_TESTS
    const auto staging_clock = _timed_stats.stale_probe == StaleProbe::Armed && !offer.compatible_prefix
        ? output_clock() : OutputClock{};
    const bool probe = staging_clock.quality == PresentationQuality::Estimated &&
                       staging_clock.revision == offer.revision && staging_clock.next_frame == offer.next_frame;
    if (probe)
        frames = 1;
#endif
    for (size_t idx = 0; idx < offer.padding; ++idx)
        _queue[(written + idx) & (queue_frames - 1)] = scheduled_midpoint;
    stage_pcm(input, written + offer.padding, frames);

#ifndef ESP_PLATFORM
    _driver->before_timed_commit();
#endif
    // The DAC IRQ belongs to the pinned core that installed it. Mask it only
    // for validation and publication. The ISR never acquires the task lock.
#ifdef ESP_PLATFORM
    portENTER_CRITICAL(&_commit_lock);
#else
    _commit_lock.lock();
#endif
    const auto sequence = _snapshot.load();
    const auto completed = (uint64_t{_callbacks_high.load()} << 32) | _callbacks.load();
    const uint32_t depth = written - _slot_read.load();
    const auto next = (completed + descriptors) * descriptor_frames + depth;
    const auto now = operation.clock.now();
    const auto guard_revision = _opening * revision_epoch + sequence;
    const bool interrupted = fault() != Error::None || operation.cancelled() || now >= operation.deadline;
    const bool stale = (sequence & 1) || offer.revision != guard_revision ||
                       offer.next_frame != next || interrupted;
    if (!stale)
    {
        _slot_written.store(written + offer.padding + frames, std::memory_order_release);
    }
#ifdef ESP_PLATFORM
    portEXIT_CRITICAL(&_commit_lock);
#else
    _commit_lock.unlock();
#endif
#ifdef UNIT_TESTS
    if (probe)
    {
        const bool eof_advanced = !(sequence & 1) && guard_revision != staging_clock.revision;
        _timed_stats.stale_probe = stale && eof_advanced && !interrupted
            ? StaleProbe::Rejected : StaleProbe::Unverified;
        _timed_stats.stale_evidence = {.offered_revision = offer.revision,
            .guard_revision = guard_revision, .offered_slot = offer.next_frame + offer.padding,
            .offered_frames = 1, .rejected_frames = stale ? 0U : 1U};
        _stale_sample = _queue[(written + offer.padding) & (queue_frames - 1)];
    }
#endif
    if (stale)
    {
        ++_timed_stats.stale_offers;
        return {0, WriteKind::WouldBlock};
    }

    if (!offer.compatible_prefix)
    {
        const auto slot = next + offer.padding;
#ifdef UNIT_TESTS
        auto &evidence = _timed_stats.stale_evidence;
        if (_timed_stats.stale_probe == StaleProbe::Rejected && !evidence.retry_frames)
        {
            evidence.retry_revision = guard_revision;
            evidence.retry_slot = slot;
            evidence.retry_frames = frames;
            evidence.matching_retry_frames = _queue[(written + offer.padding) & (queue_frames - 1)] ==
                                             _stale_sample;
        }
#endif
        if (!_timed_stats.timed_frames)
        {
            const auto pad_us = uint64_t{offer.padding} * ticks_per_second / _format.rate;
            _timed_stats.first_timed_slot = slot;
            _timed_stats.first_timed_window = {offer.next_time.earliest + pad_us,
                                               offer.next_time.latest + pad_us + 1};
            _timed_stats.first_timed_commit = now;
        }
        _timed_stats.last_timed_slot = slot + frames - 1;
        _timed_stats.timed_frames += frames;
        _timed_stats.timed_padding += offer.padding;
    }
    _peak_queued = std::max(_peak_queued, static_cast<uint32_t>(queued + offer.padding + frames));
    _accepted += frames;
    _written.store(static_cast<uint32_t>(_accepted), std::memory_order_release);
    if (frames < input.samples.size())
        ++_backpressure;
    return {frames, WriteKind::Progress};
}

void ClassicDacSink::prime_tail() noexcept
{
    if (_running)
        _flush.store(short_tail, std::memory_order_release);
}

SinkPresentation ClassicDacSink::presentation() noexcept
{
    if (_observation_frozen)
        return _presentation;
    for (size_t attempt = 0; attempt < 3; ++attempt)
    {
        const auto before = _snapshot.load();
        const auto loaded = _read.load(std::memory_order_acquire);
        const auto settled = _settled_end.load();
        const auto early_low = _earliest_low.load();
        const auto early_high = _earliest_high.load();
        const auto late_low = _latest_low.load();
        const auto late_high = _latest_high.load();
        const auto fault = _fault.load();
        if ((before & 1) || before != _snapshot.load())
            continue;
        // The outstanding ring and DMA spans are much smaller than a 32-bit wrap.
        const auto written = static_cast<uint32_t>(_accepted);
        _presentation.device_end = _accepted - (written - loaded);
        _presentation.presented_end = _accepted - (written - settled);
        if (_presentation.presented_end)
            _presentation.time = PresentationWindow{(Tick{early_high} << 32) | early_low,
                                                    (Tick{late_high} << 32) | late_low};
        _presentation.error = fault == DacFault::None ? Error::None : Error::Output;
        break;
    }
    return _presentation;
}

DacFault IRAM_ATTR ClassicDacSink::observe_eof(volatile uint16_t *destination,
                                              uint32_t frames, Tick now) noexcept
{
    if (destination == nullptr || frames != descriptor_frames)
        return DacFault::Descriptor;
    if (_learned && (now < _previous_eof || now - _previous_eof > _max_eof_gap))
        return DacFault::Timing;
    if (_learned < descriptors)
    {
        for (uint32_t index = 0; index < _learned; ++index)
            if (_buffers[index] == destination)
                return DacFault::Descriptor;
        _buffers[_learned++] = destination;
    }
    else
    {
        if (_buffers[_expected] != destination)
            return DacFault::Descriptor;
    }
    return DacFault::None;
}

DacFault IRAM_ATTR ClassicDacSink::refill(volatile uint16_t *destination, uint32_t frames,
                                         Tick now_us) noexcept
{
#ifndef ESP_PLATFORM
    _commit_lock.lock();
#endif
    const auto snapshot = _snapshot.load(std::memory_order_relaxed);
    _snapshot.store(snapshot + 1);
    const auto written = _slot_written.load(std::memory_order_acquire);
#ifndef ESP_PLATFORM
    _commit_lock.unlock();
#endif
    const auto completed = _callbacks.load(std::memory_order_relaxed) + 1;
    auto discontinuity = _fault.load(std::memory_order_relaxed);
    auto new_fault = DacFault::None;
    if (discontinuity == DacFault::None)
    {
        discontinuity = observe_eof(destination, frames, now_us);
#ifdef UNIT_TESTS
        if (_inject_timing.load(std::memory_order_acquire))
        {
            _inject_timing.store(false, std::memory_order_relaxed);
            discontinuity = DacFault::Timing;
        }
#endif
        if (discontinuity != DacFault::None)
        {
            new_fault = discontinuity;
            _discontinuities.store(_discontinuities.load(std::memory_order_relaxed) + 1,
                                   std::memory_order_relaxed);
            _fault.store(discontinuity);
        }
    }
    if (discontinuity == DacFault::None)
    {
        // EOF confirms DMA progressed. Allow a further descriptor for I2S FIFO lead.
        if (_completed_end != _settled_end.load(std::memory_order_relaxed))
        {
            _settled_end.store(_completed_end);
            _earliest_low.store(static_cast<uint32_t>(_completed_earliest));
            _earliest_high.store(static_cast<uint32_t>(_completed_earliest >> 32));
            _latest_low.store(static_cast<uint32_t>(now_us));
            _latest_high.store(static_cast<uint32_t>(now_us >> 32));
        }
        const auto end = _loaded_end[_expected];
        if (end != _completed_end)
        {
            _completed_end = end;
            _completed_earliest = _previous_eof > _max_eof_gap ? _previous_eof - _max_eof_gap : 0;
        }
    }
    auto cursor = _read.load(std::memory_order_relaxed);
    auto physical = _slot_read.load(std::memory_order_relaxed);
    const auto available = written - physical;
    _playing |= _learned == descriptors &&
                (available >= priming_frames || _flush.load(std::memory_order_acquire) != 0 ||
                 _timed_priming.load(std::memory_order_acquire));
    const auto loaded = _playing && discontinuity == DacFault::None
                            ? (available < frames ? available : frames) : 0;
    uint32_t scheduled = 0;
#ifndef ESP_PLATFORM
    auto digest = _digital_digest.load(std::memory_order_relaxed);
    const auto trace = _timed_priming.load(std::memory_order_relaxed);
    bool record_marker = trace && _digital_first.load(std::memory_order_relaxed) == 256;
#endif
    for (uint32_t idx = 0; idx < loaded; ++idx, ++physical)
    {
        const auto sample = _queue[physical & (queue_frames - 1)];
        if (sample == scheduled_midpoint)
        {
            destination[idx] = 0x8000;
            ++scheduled;
        }
        else
        {
            destination[idx] = sample << 8;
#ifndef ESP_PLATFORM
            if (trace)
                digest = digest * 33 + sample;
            if (record_marker)
            {
                const auto count_high = _callbacks_high.load(std::memory_order_relaxed) + !completed;
                const uint64_t count = (uint64_t{count_high} << 32) | completed;
                const auto slot = (count + descriptors - 1) * descriptor_frames + idx;
                _digital_low.store(static_cast<uint32_t>(slot), std::memory_order_relaxed);
                _digital_high.store(static_cast<uint32_t>(slot >> 32), std::memory_order_relaxed);
                _digital_first.store(sample, std::memory_order_release);
                record_marker = false;
            }
#endif
            ++cursor;
        }
    }
    // Refill every slot at EOF so a starved producer cannot replay old PCM.
    if (destination)
        for (uint32_t idx = loaded; idx < frames && idx < descriptor_frames; ++idx)
            destination[idx] = 0x8000;
    if (discontinuity == DacFault::None)
    {
        _loaded_end[_expected] = cursor;
        _expected = (_expected + 1) % descriptors;
    }
    if (frames > loaded)
    {
#ifdef UNIT_TESTS
        auto phase = _silence.load(std::memory_order_relaxed);
        if (discontinuity != DacFault::None)
            phase = Silence::Fault;
        else if (_flush.load(std::memory_order_relaxed) == close_flush)
            phase = Silence::Tail;
        else if (!_playing && phase == Silence::Playback)
            phase = Silence::Startup;
        auto &padding = _padding[static_cast<size_t>(phase)];
        padding.store(padding.load(std::memory_order_relaxed) + frames - loaded,
                      std::memory_order_relaxed);
#endif
        _short_refills.store(_short_refills.load(std::memory_order_relaxed) + 1,
                             std::memory_order_relaxed);
        _midpoint_frames.store(_midpoint_frames.load(std::memory_order_relaxed) + frames - loaded,
                               std::memory_order_relaxed);
    }
    if (!_saw_eof)
    {
        _first_eof = now_us;
        _saw_eof = true;
    }
    _previous_eof = now_us;
    const Tick elapsed = now_us < _first_eof ? 0 : now_us - _first_eof;
    _read.store(cursor, std::memory_order_seq_cst);
    _elapsed_low.store(static_cast<uint32_t>(elapsed));
    _elapsed_high.store(static_cast<uint32_t>(elapsed >> 32));
#ifndef ESP_PLATFORM
    _digital_digest.store(digest, std::memory_order_relaxed);
#endif
    _slot_read.store(physical, std::memory_order_release);
    _eof_low.store(static_cast<uint32_t>(now_us));
    _eof_high.store(static_cast<uint32_t>(now_us >> 32));
    _midpoint_frames.store(_midpoint_frames.load(std::memory_order_relaxed) + scheduled,
                           std::memory_order_relaxed);
    if (!completed)
        _callbacks_high.store(_callbacks_high.load(std::memory_order_relaxed) + 1);
    _callbacks.store(completed);
    _snapshot.store(snapshot + 2);
    return new_fault;
}

SinkClose ClassicDacSink::close(const Operation &operation) noexcept
{
    if (!_driver_claimed)
        return SinkClose::Quiet;
    if (_running && _accepted)
    {
        _flush.store(close_flush, std::memory_order_release);
        const auto observed = presentation();
        const auto draining = observed.presented_end != _accepted;
        if (operation.cancelled())
            _close_result = draining ? SinkClose::Discarded : SinkClose::Quiet;
        else if (fault() != Error::None)
            _close_result = draining ? SinkClose::Discarded : SinkClose::Quiet;
        else if (draining)
        {
            if (!operation.expired())
                return SinkClose::Pending;
            _close_result = SinkClose::TimedOut;
        }
        else if (!observed.time || observed.time->latest > operation.deadline)
            _close_result = SinkClose::TimedOut;
    }
    const auto before_stop = operation.clock.now();
    const auto before = _presentation;
    _running = false;
    if (_driver->stop() != Error::None)
    {
        _observation_frozen = true;
        return SinkClose::Failure;
    }
    // Callback quiescence allows a final read. Credit only evidence established before stop.
    const auto final = presentation();
    if (final.presented_end > before.presented_end &&
        (!final.time || final.time->latest > before_stop))
        _presentation = before;
    _observation_frozen = true;
    _presentation.error = fault();
    if (_accepted && _presentation.presented_end == _accepted)
        _close_result = operation.cancelled() ||
                        (_presentation.time && _presentation.time->latest <= operation.deadline)
            ? SinkClose::Quiet : SinkClose::TimedOut;
    _driver_claimed = false;
    return _close_result;
}

ClassicDacStats ClassicDacSink::stats() const noexcept
{
    auto result = _timed_stats;
    result.accepted = _written.load(std::memory_order_relaxed);
    result.backpressure = _backpressure;
    result.peak_queued = _peak_queued;
    result.reboot_required = _driver && _driver->reboot_required();
    result.open = _running;
    for (size_t attempt = 0; attempt < 3; ++attempt)
    {
        const auto before = _snapshot.load();
        if (before & 1)
            continue;
        const auto count = _callbacks.load();
        const auto count_high = _callbacks_high.load();
        const auto low = _elapsed_low.load();
        const auto high = _elapsed_high.load();
        result.completions = (uint64_t{count_high} << 32) | count;
        result.elapsed_us = (Tick{high} << 32) | low;
        result.queued = _running ? _slot_written.load() - _slot_read.load() : 0;
        result.midpoint_frames = _midpoint_frames.load(std::memory_order_relaxed);
        result.short_refills = _short_refills.load(std::memory_order_relaxed);
        result.discontinuity = _fault.load(std::memory_order_relaxed);
        result.discontinuities = _discontinuities.load(std::memory_order_relaxed);
#ifndef ESP_PLATFORM
        result.digital_digest = _digital_digest.load(std::memory_order_relaxed);
        result.first_digital_sample = _digital_first.load(std::memory_order_acquire);
        if (result.first_digital_sample < 256)
            result.digital_first_slot = (uint64_t{_digital_high.load()} << 32) | _digital_low.load();
#endif
#ifdef UNIT_TESTS
        for (size_t index = 0; index < result.padding.size(); ++index)
            result.padding[index] = _padding[index].load(std::memory_order_relaxed);
#endif
        std::atomic_thread_fence(std::memory_order_acquire);
        if (before == _snapshot.load())
        {
            result.progress_coherent = true;
            result.publication = _opening * revision_epoch + before;
            if (_running && result.completions >= descriptors && result.discontinuity == DacFault::None)
                result.append_slot = (result.completions + descriptors) * descriptor_frames + result.queued;
            break;
        }
    }
    return result;
}
} // namespace audio
