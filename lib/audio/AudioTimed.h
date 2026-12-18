#ifndef FUJINET_AUDIO_TIMED_H
#define FUJINET_AUDIO_TIMED_H

#include "AudioService.h"
#include <algorithm>

namespace audio::detail
{
inline std::optional<uint64_t> scale_position(uint64_t value, uint32_t numerator,
                                              uint32_t denominator) noexcept
{
    if (!numerator || !denominator || value / denominator > UINT64_MAX / numerator)
        return {};
    const auto whole = (value / denominator) * numerator;
    const auto remainder = ((value % denominator) * numerator) / denominator;
    if (remainder > UINT64_MAX - whole)
        return {};
    return whole + remainder;
}

inline std::optional<uint64_t> scale_boundary(uint64_t value, uint32_t numerator,
                                              uint32_t denominator) noexcept
{
    auto boundary = scale_position(value, numerator, denominator);
    if (boundary && ((value % denominator) * numerator) % denominator)
    {
        if (*boundary == UINT64_MAX)
            return {};
        ++*boundary;
    }
    return boundary;
}

struct SlotAnchor
{
    uint64_t frame = 0;
    uint64_t offset = 0;

    std::optional<uint64_t> at(uint64_t slot) const noexcept
    {
        if (slot < frame || slot - frame > UINT64_MAX - offset)
            return {};
        return offset + (slot - frame);
    }
};

inline std::optional<SlotAnchor> project_slot(uint64_t slot, Tick time, Tick anchor,
                                              uint32_t rate) noexcept
{
    if (time >= anchor)
    {
        if (const auto offset = scale_position(time - anchor, rate, ticks_per_second))
            return SlotAnchor{slot, *offset};
    }
    else if (const auto distance = scale_boundary(anchor - time, rate, ticks_per_second);
             distance && *distance <= UINT64_MAX - slot)
        return SlotAnchor{slot + *distance, 0};
    return {};
}

struct TimedInterval
{
    uint64_t begin = 0;
    uint64_t end = 0;
    uint64_t cursor = 0;
    // Offset from the transport anchor in output frames.
    uint64_t clock_frame = 0;
    Tick transport_begin = 0;
    uint64_t submitted = 0;
    uint64_t route_end = 0;
    uint64_t first_slot = 0;
    uint64_t last_slot = 0;
};

struct TimedReceipt
{
    Key key;
    Tick transport_begin = 0;
    TimedSpanResult result;
};

struct TimedSchedule
{
    static constexpr size_t capacity = 4;
    Key key;
    uint64_t native_start = 0;
    uint64_t route_epoch = 0;
    std::array<TimedInterval, capacity> intervals{};
    std::array<TimedReceipt, capacity> completed{};
    size_t head = 0;
    size_t count = 0;
    size_t completed_head = 0;
    size_t completed_count = 0;
    std::optional<Tick> transport_anchor;
    Tick wall_anchor = 0;
    Tick transport_end = 0;
    Tick last_transport_begin = 0;
    uint64_t clock_end = 0;
    uint64_t native_end = 0;
    uint64_t segment_native = 0;
    uint64_t segment_output = 0;
    uint64_t segment_slot = 0;
    Tick segment_transport = 0;
    std::optional<SlotAnchor> origin;
    uint64_t submitted_end = 0;
    uint64_t fifo_end = 0;
    bool stopped = false;
    bool sealed = false;

    Error append(const TimedSpan &span, uint32_t native_rate, uint32_t output_rate) noexcept
    {
        if (sealed || stopped)
            return Error::Closed;
        if (!route_epoch || span.route_epoch != route_epoch)
            return Error::Stale;
        if (span.native_begin < native_start || span.native_end <= span.native_begin ||
            span.native_begin < native_end)
            return Error::Invalid;
        if (count == capacity)
            return Error::Capacity;

        const auto begin = scale_boundary(span.native_begin - native_start, output_rate, native_rate);
        const auto end = scale_boundary(span.native_end - native_start, output_rate, native_rate);
        const auto transport = transport_anchor.value_or(span.transport_begin);
        const auto wall = transport_anchor ? wall_anchor : span.presentation_at;
        if (!begin || !end || span.transport_begin < transport)
            return Error::Invalid;
        const auto delta = span.transport_begin - transport;
        if (delta > UINT64_MAX - wall || wall + delta != span.presentation_at)
            return Error::Invalid;

        // External microseconds are the floor of an absolute rational boundary.
        // Contiguous spans use the segment's native origin, even at zero-width output.
        const bool contiguous = transport_anchor && span.native_begin == native_end &&
                                span.transport_begin == transport_end;
        if (transport_anchor && !contiguous &&
            (span.transport_begin < transport_end ||
             span.transport_begin <= last_transport_begin))
            return Error::Invalid;
        const auto native_origin = contiguous ? segment_native : span.native_begin;
        const auto output_origin = contiguous ? segment_output : *begin;
        const auto transport_origin = contiguous ? segment_transport : span.transport_begin;
        auto slot_origin = contiguous ? std::optional{segment_slot}
                                      : scale_boundary(delta, output_rate, ticks_per_second);
        if (!contiguous && slot_origin)
            *slot_origin = std::max(*slot_origin, clock_end);
        const auto duration = scale_position(span.native_end - native_origin,
                                             ticks_per_second, native_rate);
        if (!slot_origin || !duration || *duration > UINT64_MAX - transport_origin ||
            transport_origin + *duration - transport > UINT64_MAX - wall ||
            *end - output_origin > UINT64_MAX - *slot_origin ||
            *slot_origin + (*begin - output_origin) < clock_end)
            return Error::Invalid;

        const auto slot = *slot_origin + (*begin - output_origin);
        intervals[(head + count) % capacity] = {*begin, *end, *begin, slot, span.transport_begin};
        ++count;
        transport_anchor = transport;
        wall_anchor = wall;
        transport_end = transport_origin + *duration;
        last_transport_begin = span.transport_begin;
        clock_end = *slot_origin + (*end - output_origin);
        native_end = span.native_end;
        segment_native = native_origin;
        segment_output = output_origin;
        segment_transport = transport_origin;
        segment_slot = *slot_origin;
        return Error::None;
    }

    void finish_front() noexcept
    {
        const auto &span = intervals[head];
        TimedSpanResult result{span.submitted, span.cursor - span.begin - span.submitted};
        result.cancelled_frames = span.end - span.cursor;
        if (span.route_end)
        {
            result.fence = PresentationFence{key, route_epoch, span.route_end};
            result.first_slot = span.first_slot;
            result.last_slot = span.last_slot;
        }
        completed[completed_head] = {key, span.transport_begin, result};
        completed_head = (completed_head + 1) % capacity;
        completed_count = std::min(completed_count + 1, capacity);
        head = (head + 1) % capacity;
        --count;
    }

    void reset() noexcept
    {
        auto receipts = completed;
        const auto next = completed_head;
        const auto retained = completed_count;
        *this = {};
        completed = receipts;
        completed_head = next;
        completed_count = retained;
    }

    std::optional<TimedSpanResult> result(Key generation, Tick transport_begin) const noexcept
    {
        for (size_t index = 0; index < completed_count; ++index)
        {
            const auto &span = completed[(completed_head + capacity - 1 - index) % capacity];
            if (span.key == generation && span.transport_begin == transport_begin)
                return span.result;
        }
        return {};
    }

    std::optional<Tick> position(Tick now) const noexcept
    {
        if (!transport_anchor)
            return {};
        const auto delta = now > wall_anchor ? now - wall_anchor : 0;
        return *transport_anchor + std::min(delta, transport_end - *transport_anchor);
    }
};
} // namespace audio::detail
#endif
