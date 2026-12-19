#include "AudioJob.h"

#include "AudioByteReader.h"
#include "AudioCodecSelector.h"

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <mutex>

namespace audio::detail
{

Tick deadline_after(const Clock &clock, Tick interval) noexcept
{
    const Tick now = clock.now();
    return now + std::min(interval, std::numeric_limits<Tick>::max() - now);
}

void Job::ObservedSource::reset(ByteSource &source) noexcept
{
    _source = &source;
    _terminal.reset();
    _filled = 0;
    _replayed = 0;
}

Error Job::ObservedSource::open(std::string_view locator, const Operation &operation) noexcept
{
    return _source->open(locator, operation);
}

Transfer Job::ObservedSource::read(std::span<uint8_t> bytes, const Operation &operation) noexcept
{
    const auto status = operation_status(operation);
    if (status.flow != Flow::Data)
        return status;
    if (_replayed < _filled && !bytes.empty())
    {
        const auto count = std::min(bytes.size(), _filled - _replayed);
        std::copy_n(_prefix.data() + _replayed, count, bytes.begin());
        _replayed += count;
        return {Flow::Data, count};
    }
    if (_terminal)
        return *_terminal;
    const auto result = _source->read(bytes, operation);
    if (result.flow == Flow::Cancelled || result.flow == Flow::Failure ||
        result.flow == Flow::End)
        _terminal = result;
    return result;
}

Transfer Job::ObservedSource::probe(const Operation &operation) noexcept
{
    const auto result = read_exact(*_source, _prefix, _filled, operation);
    if (result.flow == Flow::End || result.flow == Flow::Failure || result.flow == Flow::Cancelled)
        _terminal = result;
    return result;
}

SeekResult Job::ObservedSource::seek_bytes(uint64_t offset, const Operation &operation) noexcept
{
    const auto result = _source->seek_bytes(offset, operation);
    if (result.error == Error::None && result.cursor == SeekCursor::Positioned)
    {
        _terminal.reset();
        _replayed = _filled;
    }
    return result;
}

void Job::prepare(const Intent &request, size_t owner, const Clock &time,
                 const Config &limits, Format output) noexcept
{
    if (++invocation == 0)
        std::abort();
    intent = request;
    lane = owner;
    clock = &time;
    config = &limits;
    format = output;
    status = {State::Opening, Cleanup::Held, {}, Error::None, {}, 0};
    status.gain = request.gain;
    status.native_start_frame = request.start_frame.value_or(0);
    gain_ramp.reset(request.gain);
    retirement.reset();
    prime_until = 0;
    primed = false;
    sync->cancelled.store(false);
    sync->progress.store(State::Opening);
    native = {};
    ready_frames = 0;
    ready_offset = 0;
    produced_frames = 0;
    input_ended = false;
    _write_offset = 0;
    _input_end.reset();
    _ready = false;
    finished_at = 0;
    _read_until = 0;
    _start_until = deadline_after(time, limits.startup_timeout);
}

void Job::observe_native() noexcept
{
    if (sync->progress.load() == State::Opening)
        return;
    status.native_format = native.format;
    status.length_frames = native.length_frames;
    status.seek = native.seek;
}

Step Job::step() noexcept
{
    if (sync->cancelled.load())
        return finish({Terminal::Stopped, Error::None, {}});
    if (!_ready)
        return start();

    size_t readable;
    {
        std::lock_guard guard(sync->exchange);
        readable = ready_frames;
    }
    if (_input_end)
        return readable || (intent.timed && _input_end->reason == Terminal::Completed)
            ? Step::Wait : finish(*_input_end);
    const size_t frames = std::min({size_t{config->block_frames}, capacity_frames - readable,
                                    capacity_frames - _write_offset});
    if (!frames)
    {
        return Step::Wait;
    }

    if (_read_until == 0)
        _read_until = deadline_after(*clock, config->read_timeout);
    const Operation operation{*clock, sync->cancelled, _read_until};
    if (operation.expired())
        return end_input({Terminal::Failed, Error::Timeout, {}});

    const auto result = _converter.read(
        *_producer,
        {format, {samples + _write_offset * format.channels, frames * format.channels}},
        operation);
    const auto &source_end = _source ? _observed.terminal() : std::nullopt;
    if (operation.cancelled() || result.flow == Flow::Cancelled ||
        (source_end && source_end->flow == Flow::Cancelled))
        return finish({Terminal::Stopped, Error::None, {}});
    if (source_end && source_end->flow == Flow::Failure && result.flow != Flow::Data)
        return end_input(
            {Terminal::Failed,
             source_end->error == Error::None ? Error::Source : source_end->error,
             {}});
    if (result.flow == Flow::Failure)
        return end_input({Terminal::Failed,
                          result.error == Error::None ? Error::Source : result.error, {}});
    if (result.flow == Flow::End)
    {
        if (result.count != 0)
            return end_input({Terminal::Failed, Error::Decode, {}});
        const auto evidence = source_end ? source_end->evidence : result.evidence;
        const bool disconnected = intent.use == StreamUse::Live;
        return end_input({disconnected ? Terminal::LiveDisconnected : Terminal::Completed,
                          Error::None, evidence, result.integrity});
    }
    if (result.flow == Flow::WouldBlock && result.count == 0)
    {
        sync->progress.store(State::Buffering);
        return Step::Wait;
    }
    if (result.flow != Flow::Data || result.count == 0 ||
        result.count > frames)
        return end_input({Terminal::Failed, Error::Decode, {}});

    // Publish the producer's span only after conversion has finished writing it.
    _write_offset += result.count;
    if (_write_offset == capacity_frames)
        _write_offset = 0;
    {
        std::lock_guard guard(sync->exchange);
        ready_frames += result.count;
        produced_frames += result.count;
    }
    sync->progress.store(State::Ready);
    _read_until = 0;
    return Step::Again;
}

Step Job::start() noexcept
{
    const Operation operation{*clock, sync->cancelled, _start_until};
    const std::string_view locator{intent.locator.data(), intent.size};
    if (operation.expired())
        return finish({Terminal::Failed, Error::Timeout, {}});
    if (!_producer)
    {
        const auto created = create_producer(locator, operation);
        if (operation.cancelled() || created.flow == Flow::Cancelled)
            return finish({Terminal::Stopped, Error::None, {}});
        if (created.flow == Flow::WouldBlock)
            return Step::Wait;
        if (created.flow != Flow::Data)
            return finish({Terminal::Failed, created.error, {}});
    }
    const auto opened = _producer->open(locator, operation);
    if (operation.cancelled())
        return finish({Terminal::Stopped, Error::None, {}});
    if (opened.error != Error::None)
    {
        const auto &terminal = _observed.terminal();
        Error error = opened.error;
        if (_source && terminal && terminal->flow == Flow::Failure)
            error = terminal->error == Error::None ? Error::Source : terminal->error;
        return finish({Terminal::Failed, error, {}});
    }
    if (operation.expired())
        return finish({Terminal::Failed, Error::Timeout, {}});
    if (opened.state == ProducerStart::WouldBlock)
        return Step::Wait;
    if (const auto error = _converter.configure(opened.format, format, intent.channels);
        error != Error::None)
        return finish({Terminal::Failed, error, {}});
    if (intent.start_frame)
    {
        if (opened.seek != SeekCapability::RandomAccess)
            return finish({Terminal::Failed, Error::Unsupported, {}});
        const auto sought = _producer->seek_frames(*intent.start_frame, operation);
        if (operation.cancelled())
            return finish({Terminal::Stopped, Error::None, {}});
        if (operation.expired())
            return finish({Terminal::Failed, Error::Timeout, {}});
        if (sought.error != Error::None || sought.cursor != SeekCursor::Positioned)
            return finish({Terminal::Failed,
                           sought.error == Error::None ? Error::Source : sought.error, {}});
    }
    native = opened;
    if (intent.use == StreamUse::Live)
        native.seek = SeekCapability::Sequential;
    _ready = true;
    sync->progress.store(State::Ready);
    return Step::Again;
}

Transfer Job::create_producer(std::string_view locator, const Operation &operation) noexcept
{
    if (!intent.source)
    {
        _producer = intent.producer(intent.pcm_context);
        return _producer ? Transfer{Flow::Data}
                         : Transfer{Flow::Failure, 0, Error::Allocation};
    }

    if (!_source)
    {
        _source = intent.source(intent.source_context);
        if (!_source)
            return {Flow::Failure, 0, Error::Allocation};
        _observed.reset(*_source);
        const auto opened = _observed.open(locator, operation);
        if (opened != Error::None)
            return {Flow::Failure, 0, opened};
    }

    if (intent.automatic || intent.codecs.front().matches)
    {
        const auto probed = _observed.probe(operation);
        if (probed.flow != Flow::Data && probed.flow != Flow::End)
            return probed;
    }

    const auto *codec = select_codec(intent.codecs, _source->info().seek, intent.automatic,
                                     locator, {intent.mime.data(), intent.mime_size},
                                     _observed.prefix());
    if (!codec)
        return {Flow::Failure, 0, Error::Unsupported};
    auto decoder = codec->create(codec->context);
    if (!decoder)
        return {Flow::Failure, 0, Error::Allocation};
    decoder->bind(_observed);
    _producer = std::move(decoder);
    return {Flow::Data};
}

Step Job::end_input(Outcome result) noexcept
{
    _producer.reset();
    _source.reset();
    _input_end = result;
    bool drained;
    {
        std::lock_guard guard(sync->exchange);
        input_ended = true;
        drained = ready_frames == 0;
    }
    return drained && !(intent.timed && result.reason == Terminal::Completed)
        ? finish(result) : Step::Wait;
}

Step Job::finish(Outcome result) noexcept
{
    _producer.reset();
    _source.reset();
    outcome = result;
    finished_at = clock->now();
    return Step::Done;
}
} // namespace audio::detail
