#include "AudioService.h"

#include "AudioJob.h"
#include "AudioTimed.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <new>
#include <thread>

namespace audio
{
namespace
{
using detail::deadline_after;
using detail::Intent;
using detail::Job;
using detail::Mixer;
using detail::Mutex;
using detail::Outcome;

constexpr size_t no_job = max_workers;
constexpr uint32_t conversion_cpu_cost = 4;
constexpr uint32_t mixer_cpu_cost = 1;
constexpr uint32_t pcm_cpu_cost = conversion_cpu_cost + mixer_cpu_cost;
constexpr auto fields =
    std::array{&Resources::workers,  &Resources::decoders, &Resources::psram,
               &Resources::internal, &Resources::dma,      &Resources::cpu};

uint64_t prebuffer_frames(uint32_t rate, Tick duration) noexcept
{
    return (duration * rate + ticks_per_second - 1) / ticks_per_second;
}

uint64_t pcm_bytes(const Config &config, LaneClass lane) noexcept
{
    return (prebuffer_frames(config.output.rate, config.prebuffer_for(lane)) + config.block_frames) *
           config.output.channels * sizeof(int16_t);
}

bool valid_format(Format format, size_t frames) noexcept
{
    return format.rate != 0 && format.channels != 0 && frames != 0 &&
           frames <= max_block_samples / format.channels &&
           format.encoding == SampleEncoding::Signed16;
}

Tick presentation_bound(const SessionPresentation &position) noexcept
{
    return position.time ? position.time->latest : position.observed_at;
}

struct Record
{
    uint64_t generation = 0;
    Status status;
};

struct Contributor
{
    uint64_t registration = 0;
    uint64_t generation = 0;
    bool operator==(const Contributor &) const = default;
};

struct TimedOffer
{
    Key key;
    uint64_t epoch = 0;
    Tick span = 0;
    size_t skipped = 0;
    size_t padding = 0;
    uint64_t slot = 0;
    detail::SlotAnchor anchor;
};

struct MixBatch
{
    std::array<const int16_t *, max_workers> inputs{};
    std::array<bool, max_workers> underruns{};
    std::array<Contributor, max_clients> contributors{};
    size_t frames = 0;
    size_t compatible_gap = 0;
    bool guarded_gap = false;
    size_t exclusive_job = max_workers;
    std::optional<TimedOffer> timed;
};

struct PresentationSpan
{
    uint64_t end = 0;
    std::array<Contributor, max_clients> contributors{};
};

struct Lane
{
    bool registered = false;
    bool paused = false;
    LaneClass kind = LaneClass::Media;
    uint64_t registration = 0;
    uint64_t revision = 0;
    Record current;
    std::array<Record, 2> history{};
    // Pending admission and the current drain's reopen recipe share one slot.
    std::optional<Intent> request;
    std::optional<Outcome> draining;
    Tick drain_until = 0;
    size_t job = no_job;
    Resources held;
    bool charged = false;

    const Intent *pending() const noexcept { return request && !draining ? &*request : nullptr; }

    void remember(Record record) noexcept
    {
        for (auto &slot : history)
        {
            if (slot.generation == record.generation)
            {
                slot = record;
                return;
            }
            if (slot.generation < record.generation)
                std::swap(slot, record);
        }
    }

    void finish(uint64_t generation, Status status, Outcome result) noexcept
    {
        status.state = State::Terminal;
        status.terminal = result.reason;
        status.error = result.error;
        status.evidence = result.evidence;
        status.integrity = result.integrity;
        if (generation == current.generation)
            current.status = status;
        else
            remember({generation, status});
        ++revision;
    }

    void release_record(uint64_t generation, const Status &final) noexcept
    {
        Record *record = current.generation == generation ? &current : nullptr;
        if (!record)
            for (auto &previous : history)
                if (previous.generation == generation)
                    record = &previous;
        if (!record)
            return;
        record->status.cleanup = final.cleanup;
        record->status.produced_frames = final.produced_frames;
        record->status.queued_frames = final.queued_frames;
        record->status.submitted_frames = final.submitted_frames;
        record->status.skipped_frames = final.skipped_frames;
    }
};
} // namespace

class Domain::Impl
{
public:
    struct RouteLease
    {
        Lease token;
        ReservationPolicy policy = ReservationPolicy::Exclusive;
        ReservationState state = ReservationState::Invalid;
        uint64_t epoch = 0;
        uint64_t handoff = 0;
        Tick deadline = 0;
        Error error = Error::None;
        std::array<Contributor, max_clients> affected{};
    };

    struct CommittedContribution
    {
        Contributor identity;
        uint64_t end = 0;
    };

    struct Sync
    {
        Mutex lock;
        std::atomic<bool> route_cancel{false};
        std::atomic<bool> discard{false};
        std::atomic<bool> handoff_pending{false};
        std::array<Job::Sync, max_workers> jobs{};
    };

    Impl(const Domain &owner, uint64_t instance, const Config &config, Adapters adapters,
         Runtime &runtime, std::unique_ptr<Clock> clock, std::unique_ptr<Sink> sink,
         Sync &storage, size_t standing_bytes) noexcept
        : owner(owner), instance(instance), config(config), adapters(adapters),
          runtime(&runtime), clock(std::move(clock)), sink(std::move(sink)), sync(storage)
    {
        used.standing_internal_bytes = standing_bytes;
        route.master_gain = config.master_gain;
    }

    Error start() noexcept
    {
        if (const auto error = sync.lock.initialize(); error != Error::None)
            return error;
        for (size_t index = 0; index < runtime->capacity(); ++index)
        {
            jobs[index].bind(sync.jobs[index]);
            if (const auto error = sync.jobs[index].exchange.initialize(); error != Error::None)
                return error;
        }
        return runtime->start();
    }

    ~Impl()
    {
        if (sink_active || std::any_of(lanes.begin(), lanes.end(),
                                       [](const Lane &lane) { return lane.charged; }))
            std::abort();
    }

    bool authorized(Admin admin) const noexcept
    {
        return admin._domain == &owner && admin._instance == instance;
    }

    bool allows(size_t index) const noexcept
    {
        return lease.state == ReservationState::Invalid ||
            (index == lease.token._client._slot &&
             lanes[index].registration == lease.token._client._registration) ||
            (lease.policy == ReservationPolicy::AllowSpeech && lanes[index].kind == LaneClass::Speech);
    }

    void start_handoff(ReservationState state) noexcept
    {
        const bool abandoning_acquisition = lease.state == ReservationState::Pending &&
                                            state == ReservationState::Releasing;
        lease.state = state;
        if (!abandoning_acquisition)
        {
            lease.epoch = route.epoch;
            lease.handoff = 0;
            lease.affected = {};
        }
        lease.deadline = deadline_after(*clock, config.sink_timeout);
        sync.handoff_pending.store(true);
        const auto client = lease.token._client;
        for (size_t index = 0; index < lanes.size(); ++index)
        {
            const auto &lane = lanes[index];
            const bool owner_lane = index == client._slot && lane.registration == client._registration;
            const bool preempt = state == ReservationState::Pending && !allows(index);
            if ((owner_lane || preempt) && lane.job != no_job)
                lease.affected[index] = {lane.registration, jobs[lane.job].intent.generation};

            for (size_t kind = 0; kind < committed[index].size(); ++kind)
            {
                const auto &entry = committed[index][kind];
                const bool owner_tail = index == client._slot &&
                                        entry.identity.registration == client._registration;
                const bool conflict = state == ReservationState::Pending &&
                    (lease.policy == ReservationPolicy::Exclusive || kind == 0);
                if (owner_tail || conflict)
                    lease.handoff = std::max(lease.handoff, entry.end);
            }
        }
        if (lease.handoff > route.presentation.presented_end &&
            route.presentation.quality != PresentationQuality::Unknown)
            prime_through = std::max(prime_through, lease.handoff);
    }

    void record_handoff(size_t index, Contributor identity) noexcept
    {
        const auto speech = lanes[index].kind == LaneClass::Speech;
        committed[index][speech ? 1 : 0] = {identity, route.accepted_frames};
        if (sync.handoff_pending.load() && route.epoch == lease.epoch &&
            lease.affected[index] == identity)
            lease.handoff = route.accepted_frames;
        if (transport_paused && route.epoch == paused_epoch &&
            index == lease.token._client._slot && paused_job == identity)
            paused_end = route.accepted_frames;
    }

    bool boundary_safe(uint64_t epoch, uint64_t end) const noexcept
    {
        return !sink_active || route.epoch != epoch ||
               (!sink_closing && !discard_requested && route.presentation.presented_end >= end);
    }

    void complete_handoff() noexcept
    {
        if (!sync.handoff_pending.load() && !pause_pending.load())
            return;
        std::lock_guard guard(sync.lock);
        if (transport_paused)
        {
            if (boundary_safe(paused_epoch, paused_end))
                pause_pending.store(false);
            else if (route.error == Error::None && clock->now() >= pause_until)
                fail_route(Error::Timeout);
        }
        if (!sync.handoff_pending.load())
            return;
        for (size_t index = 0; index < lanes.size(); ++index)
        {
            const auto &lane = lanes[index];
            if (lane.job != no_job && lease.affected[index] ==
                Contributor{lane.registration, jobs[lane.job].intent.generation})
                return;
        }
        if (!boundary_safe(lease.epoch, lease.handoff))
        {
            if (route.error != Error::None)
                lease.error = route.error;
            else if (clock->now() >= lease.deadline)
            {
                lease.error = Error::Timeout;
                fail_route(lease.error);
            }
            return;
        }
        lease.state = lease.state == ReservationState::Pending
            ? ReservationState::Held : ReservationState::Invalid;
        sync.handoff_pending.store(false);
    }

    void end_transport(Lane &lane, Terminal reason, TransportStop mode) noexcept
    {
        if (const auto position = timed.position(clock->now()))
            saved_transport = position;
        if (timed.key.generation && !timed.stopped)
        {
            paused_epoch = timed.route_epoch;
            paused_end = timed.submitted_end;
            paused_job = {lane.registration, timed.key.generation};
            pause_until = deadline_after(*clock, config.sink_timeout);
            transport_paused = sink_active;
            pause_pending.store(transport_paused);
        }
        stop_timing();
        cancel_pending(lane, reason);
        retire(lane, reason);
        adjust(lane);
        if (mode == TransportStop::Discard && sink_active)
        {
            discard_requested = true;
            sync.discard.store(true);
        }
    }

    void stop_timing() noexcept
    {
        if (timed.key.generation)
            timed.stopped = true;
        clock_until = 0;
    }

    void settle_timing_stop() noexcept
    {
        std::lock_guard guard(sync.lock);
        if (!timed.stopped)
            return;
        while (timed.count)
            timed.finish_front();
        timed.reset();
    }

    Lane *lookup(Client client) noexcept
    {
        if (client._domain != &owner || client._instance != instance ||
            client._slot >= lanes.size())
            return nullptr;
        auto &lane = lanes[client._slot];
        return lane.registered && lane.registration == client._registration ? &lane : nullptr;
    }

    const Capacity &limit(LaneClass kind) const noexcept
    {
        return kind == LaneClass::Media ? config.media : config.speech;
    }

    Capacity &bill(LaneClass kind) noexcept
    {
        return kind == LaneClass::Media ? used.media : used.speech;
    }

    success_is_true reserve(Lane &lane, Resources claim) noexcept
    {
        auto &usage = bill(lane.kind);
        const auto &budget = limit(lane.kind);
        if (!lane.charged && usage.sessions == budget.sessions)
            RETURN_ERROR_AS_FALSE();
        for (auto field : fields)
        {
            const auto others = usage.resources.*field - lane.held.*field;
            if (claim.*field > budget.resources.*field - others)
                RETURN_ERROR_AS_FALSE();
        }
        for (auto field : fields)
            usage.resources.*field = usage.resources.*field - lane.held.*field + claim.*field;
        if (!lane.charged)
            ++usage.sessions;
        lane.charged = true;
        lane.held = claim;
        RETURN_SUCCESS_AS_TRUE();
    }

    void adjust(Lane &lane) noexcept
    {
        if (lane.job != no_job || lane.pending() || lane.draining)
        {
            Resources cost = lane.pending() ? lane.pending()->cost : Resources{};
            if (lane.job != no_job)
                for (auto field : fields)
                    cost.*field = std::max(cost.*field, jobs[lane.job].intent.cost.*field);
            if (reserve(lane, cost).is_error())
                std::abort();
        }
        else if (lane.charged)
        {
            auto &usage = bill(lane.kind);
            --usage.sessions;
            for (auto field : fields)
                usage.resources.*field -= lane.held.*field;
            lane.charged = false;
            lane.held = {};
        }
    }

    Error describe(const Request &request, LaneClass lane, Intent &intent) const noexcept
    {
        if (request.locator.size() > intent.locator.size() ||
            request.locator.find('\0') != std::string_view::npos ||
            request.gain.permille > Gain::unity)
            return Error::Invalid;
        intent.size = request.locator.size();
        std::copy(request.locator.begin(), request.locator.end(), intent.locator.begin());
        intent.use = request.use;
        intent.channels = request.channels;
        intent.gain = request.gain;

        if (request.codec || request.hints)
        {
            if (const auto error = describe_source(request, intent); error != Error::None)
                return error;
        }
        else
        {
            if (request.adapter >= adapters.producers.size())
                return Error::Unsupported;
            const auto &producer = adapters.producers[request.adapter];
            intent.producer = producer.create;
            intent.pcm_context = producer.context;
            intent.cost = producer.cost;
            if (!intent.producer || intent.cost.workers != 0 || intent.cost.decoders != 0)
                return Error::Invalid;
        }

        const auto bytes = static_cast<uint32_t>(pcm_bytes(config, lane));
        if (intent.cost.psram > UINT32_MAX - bytes ||
            intent.cost.cpu > UINT32_MAX - pcm_cpu_cost)
            return Error::Invalid;
        intent.cost.psram += bytes;
        intent.cost.cpu += pcm_cpu_cost;
        intent.cost.workers = 1;
        return Error::None;
    }

    Error describe_source(const Request &request, Intent &intent) const noexcept
    {
        if (request.adapter >= adapters.sources.size() ||
            (request.codec && *request.codec >= adapters.codecs.size()))
            return Error::Unsupported;
        const auto &source = adapters.sources[request.adapter];
        const auto separator = request.locator.find(':');
        if (!source.create || source.cost.decoders != 0 || source.cost.workers != 0 ||
            separator == std::string_view::npos || separator + 1 == request.locator.size() ||
            request.locator.substr(0, separator) != source.scheme)
            return Error::Invalid;

        if (request.hints)
        {
            const auto mime = request.hints->mime_type;
            if (mime.size() > intent.mime.size() || mime.find('\0') != std::string_view::npos)
                return Error::Invalid;
            intent.mime_size = mime.size();
            std::ranges::copy(mime, intent.mime.begin());
        }
        intent.source = source.create;
        intent.source_context = source.context;
        intent.automatic = !request.codec;
        intent.codecs = request.codec ? adapters.codecs.subspan(*request.codec, 1) : adapters.codecs;

        Resources envelope;
        for (const auto &codec : intent.codecs)
        {
            if (intent.automatic && !codec.matches)
                continue;
            if (!codec.create || codec.cost.decoders != 1 || codec.cost.workers != 0)
                return Error::Invalid;
            intent.stack_bytes = std::max(intent.stack_bytes, codec.worker_stack_bytes);
            for (auto field : fields)
                envelope.*field = std::max(envelope.*field, codec.cost.*field);
        }
        if (envelope.decoders == 0)
            return Error::Unsupported;
        for (auto field : fields)
        {
            if (envelope.*field > UINT32_MAX - source.cost.*field)
                return Error::Invalid;
            intent.cost.*field = source.cost.*field + envelope.*field;
        }
        return Error::None;
    }

    size_t select_worker(const Lane &lane, size_t stack_bytes) const noexcept
    {
        size_t best = no_job;
        for (size_t slot = 0; slot < runtime->capacity(); ++slot)
        {
            const auto profile = runtime->worker_profile(slot);
            if (profile.stack_bytes < stack_bytes ||
                (profile.use == WorkerUse::Media && lane.kind != LaneClass::Media) ||
                (profile.use == WorkerUse::Speech && lane.kind != LaneClass::Speech) ||
                (slot != lane.job && jobs[slot].lane != max_clients))
                continue;
            if (std::ranges::any_of(lanes, [&](const Lane &other) {
                    return &other != &lane && other.pending() && other.pending()->worker == slot;
                }))
                continue;
            if (best == no_job || profile.stack_bytes < runtime->worker_profile(best).stack_bytes ||
                (profile.stack_bytes == runtime->worker_profile(best).stack_bytes && slot == lane.job))
                best = slot;
        }
        return best;
    }

    Admission enqueue(Lane &lane, Client client, Intent &intent, Terminal reason) noexcept
    {
        intent.worker = select_worker(lane, intent.stack_bytes);
        if (intent.worker == no_job)
            return {Error::Capacity, {}};
        Resources claim = intent.cost;
        if (lane.job != no_job)
            for (auto field : fields)
                claim.*field = std::max(claim.*field, jobs[lane.job].intent.cost.*field);
        if (reserve(lane, claim).is_error())
            return {Error::Capacity, {}};

        cancel_pending(lane, Terminal::Superseded);
        retire(lane, reason);
        if (lane.current.status.terminal)
            lane.remember(lane.current);
        intent.generation = lane.current.generation + 1;
        lane.current = {intent.generation,
                         {State::Accepted, Cleanup::Held, {}, Error::None, {}, 0}};
        lane.current.status.gain = intent.gain;
        lane.current.status.native_start_frame = intent.start_frame.value_or(0);
        lane.request = intent;
        if (reason == Terminal::Replaced)
            lane.paused = false;
        ++lane.revision;
        return {Error::None, {client, intent.generation}};
    }

    void request_tail_prime(const SessionPresentation &position) noexcept
    {
        if (position.tail == FenceResult::Pending)
            prime_through = std::max(prime_through, position.submitted_end);
    }

    void retire(Lane &lane, Terminal reason, Error error = Error::None) noexcept
    {
        if (lane.draining)
        {
            lane.finish(lane.current.generation, lane.current.status, {reason, error, {}});
            request_tail_prime(lane.current.status.presentation);
            lane.draining.reset();
            lane.request.reset();
        }
        if (lane.job != no_job)
        {
            auto &job = jobs[lane.job];
            if (!job.retirement)
            {
                job.retirement = Outcome{reason, error, {}};
                job.retire_at = deadline_after(*clock, config.retire_timeout);
                job.sync->cancelled.store(true);
                request_tail_prime(job.status.presentation);
            }
        }
    }

    void cancel_pending(Lane &lane, Terminal reason, Error error = Error::None) noexcept
    {
        if (lane.pending())
        {
            Status status{State::Accepted, Cleanup::Released, {}, Error::None, {}, 0};
            status.gain = lane.pending()->gain;
            status.native_start_frame = lane.pending()->start_frame.value_or(0);
            lane.finish(lane.pending()->generation, status, {reason, error, {}});
            lane.request.reset();
        }
    }

    void expire_retirement(Job &job, Cleanup cleanup) noexcept
    {
        if (job.status.terminal)
            return;
        auto &lane = lanes[job.lane];
        const Outcome timeout{Terminal::RetirementDeadline, Error::Timeout, {}};
        job.status.cleanup = cleanup;
        lane.finish(job.intent.generation, job.status, timeout);
        job.status.terminal = timeout.reason;
        cancel_pending(lane, timeout.reason, timeout.error);
    }

    void collect(size_t index) noexcept
    {
        auto &job = jobs[index];
        if (job.lane == max_clients)
            return;
        if (job.sync->cancelled.load())
            runtime->wake(index);
        // A missed reap only proves handoff was unavailable at this observation.
        const Tick observed_at = clock->now();
        if (runtime->reap(index, job.invocation).is_success())
        {
            runtime->release_samples(job.samples);
            job.samples = nullptr;
            std::lock_guard guard(sync.lock);
            if (job.retirement && job.finished_at >= job.retire_at)
                expire_retirement(job, Cleanup::Released);
            finalize(index, job.retirement.value_or(job.outcome));
            return;
        }

        std::lock_guard guard(sync.lock);
        auto &lane = lanes[job.lane];
        if (job.retirement && observed_at >= job.retire_at && !job.status.terminal)
        {
            expire_retirement(job, Cleanup::Quarantined);
            adjust(lane);
        }
        if (job.intent.generation == lane.current.generation && !job.retirement)
        {
            auto state = job.sync->progress.load();
            job.observe_native();
            {
                std::lock_guard exchange_guard(job.sync->exchange);
                job.status.produced_frames = job.produced_frames;
                job.status.queued_frames = job.ready_frames;
            }
            if (lane.paused)
                state = State::Paused;
            else if (job.status.submitted_frames)
            {
                std::lock_guard exchange_guard(job.sync->exchange);
                state = (job.intent.timed || job.primed) &&
                        (job.ready_frames || state == State::Ready)
                            ? State::Running
                            : State::Buffering;
            }
            if (lane.current.status.state != state ||
                lane.current.status.native_format != job.status.native_format)
                ++lane.revision;
            job.status.state = state;
            lane.current.status = job.status;
        }
    }

    void finalize(size_t index, Outcome result) noexcept
    {
        auto &job = jobs[index];
        auto &lane = lanes[job.lane];
        job.observe_native();
        job.status.cleanup = Cleanup::Released;
        job.status.produced_frames = job.produced_frames;
        job.status.queued_frames = 0;
        request_tail_prime(job.status.presentation);
        const bool natural = result.reason == Terminal::Completed ||
                             result.reason == Terminal::LiveDisconnected;
        if (natural && job.intent.timed &&
            (job.status.presentation.tail == FenceResult::OutputError ||
             job.status.presentation.tail == FenceResult::Invalidated))
            result = {Terminal::Failed, route.error == Error::None ? Error::Output : route.error, {}};
        if (natural && job.status.presentation.tail == FenceResult::Pending)
        {
            lane.draining = result;
            lane.drain_until = deadline_after(*clock, config.sink_timeout);
            lane.current.status = job.status;
            if (job.status.seek == SeekCapability::RandomAccess)
                lane.request = job.intent;
        }
        else if (!job.status.terminal)
            lane.finish(job.intent.generation, job.status, result);
        else
            lane.release_record(job.intent.generation, job.status);
        ++lane.revision;
        lane.job = no_job;
        job.lane = max_clients;
        adjust(lane);
    }

    void dispatch(size_t lane_index) noexcept
    {
        size_t index;
        {
            std::lock_guard guard(sync.lock);
            auto &lane = lanes[lane_index];
            if (!lane.pending() || lane.job != no_job || closing || !sink_active ||
                sink_closing || discard_requested || route.error != Error::None)
                return;
            index = lane.pending()->worker;
            auto &slot = jobs[index];
            if (slot.lane != max_clients)
                std::abort();
            slot.prepare(*lane.pending(), lane_index, *clock, config, negotiated);
            const auto prebuffer = config.prebuffer_for(lane.kind);
            slot.prime_frames = std::min(prebuffer_frames(negotiated.rate, prebuffer),
                                         prebuffer_frames(config.output.rate, prebuffer));
            lane.job = index;
            lane.request.reset();
            lane.current.status = slot.status;
            if (slot.intent.timed && timed.key.generation == slot.intent.generation)
                timed.route_epoch = route.epoch;
            ++lane.revision;
        }

        auto &job = jobs[index];
        job.capacity_frames = job.prime_frames + config.block_frames;
        job.samples = runtime->allocate_samples(job.capacity_frames * negotiated.channels);
        const Error error =
            job.samples ? runtime->launch(index, job.invocation, job) : Error::Allocation;
        if (error != Error::None)
        {
            if (job.samples)
                runtime->release_samples(job.samples);
            job.samples = nullptr;
            std::lock_guard guard(sync.lock);
            finalize(index, job.retirement.value_or(Outcome{Terminal::Failed, error, {}}));
        }
    }

    void fail_route(Error error) noexcept
    {
        route.error = error;
        const bool schedule_finished = !timed.stopped && timed.sealed && !timed.count;
        stop_timing();
        for (auto &lane : lanes)
        {
            cancel_pending(lane, Terminal::Failed, error);
            if (lane.job != no_job)
            {
                const auto &job = jobs[lane.job];
                if (job.intent.timed && schedule_finished && timed.key.client._slot == job.lane &&
                    timed.key.generation == job.intent.generation &&
                    (!job.status.submitted_frames || job.status.presentation.tail == FenceResult::Presented))
                {
                    retire(lane, Terminal::Completed);
                    continue;
                }
                std::lock_guard guard(job.sync->exchange);
                if (!job.intent.timed && job.input_ended && job.ready_frames == 0 &&
                    job.status.presentation.tail == FenceResult::Presented)
                    continue;
            }
            retire(lane, Terminal::Failed, error);
            adjust(lane);
        }
    }

    void open_if_needed() noexcept
    {
        {
            std::lock_guard guard(sync.lock);
            if (closing || sink_active || route.error != Error::None ||
                std::none_of(lanes.begin(), lanes.end(),
                             [](const Lane &lane) { return lane.pending() != nullptr; }))
                return;
            if (route.epoch == UINT64_MAX)
            {
                fail_route(Error::Capacity);
                return;
            }
            // A concurrent shutdown must observe the in-progress open.
            sink_active = true;
        }
        const auto started = clock->now();
        const Operation operation{*clock, sync.route_cancel, deadline_after(*clock, config.sink_timeout)};
        const auto opened = sink->open(config.output, operation);
        const bool expired = operation.expired();
        std::lock_guard guard(sync.lock);
        if (closing)
            return;
        if (opened.error != Error::None || expired)
        {
            fail_route(opened.error == Error::None ? Error::Timeout : opened.error);
            return;
        }
        if (!valid_format(opened.format, config.block_frames) ||
            opened.format.channels > config.output.channels)
        {
            fail_route(Error::Output);
            return;
        }
        negotiated = opened.format;
        credit_elapsed_cap = (2 * quantum_cost() - 1) / negotiated.rate + 1;
        render_credit = quantum_cost();
        quantum_left = 0;
        measured_at = clock->now();
        initial_mix_until = 0;
        gain_ramp_frames = (negotiated.rate - 1) / 200 + 1;
        master_ramp.reset(route.master_gain);
        ++route.epoch;
        route.accepted_frames = 0;
        committed = {};
        route.presentation = {};
        route.unresolved = FenceResult::Unavailable;
        route_started_at = started;
        presentation_sealed = false;
        prime_through = 0;
    }

    Tick quantum_cost() const noexcept { return config.block_frames * ticks_per_second; }

    void accrue_render_credit(Tick now) noexcept
    {
        // Keep one quantum of clock jitter without accumulating an unbounded idle debt.
        const Tick limit = 2 * quantum_cost();
        const Tick elapsed = std::min(now - measured_at, credit_elapsed_cap);
        render_credit = std::min(limit, render_credit + elapsed * negotiated.rate);
        measured_at = now;
    }

    void discard_timed_prefix(Job &job, size_t index, uint64_t cursor) noexcept
    {
        const auto drop = std::min<uint64_t>(job.ready_frames, cursor - timed.fifo_end);
        if (!drop)
            return;
        job.ready_frames -= drop;
        job.ready_offset = (job.ready_offset + drop) % job.capacity_frames;
        timed.fifo_end += drop;
        runtime->wake(index);
    }

    void select_timed(Job &job, size_t index, MixBatch &batch, const OutputClock &output) noexcept
    {
        if (timed.stopped || timed.key.generation != job.intent.generation ||
            timed.route_epoch != route.epoch)
            return;
        if (!timed.count)
        {
            if (timed.sealed)
                retire(lanes[job.lane], Terminal::Completed);
            return;
        }
        if (output.quality == PresentationQuality::Unknown)
        {
            batch.frames = 0;
            return;
        }

        const auto earliest = timed.origin ? timed.origin : detail::project_slot(
            output.next_frame, output.next_time.earliest, timed.wall_anchor, negotiated.rate);
        const auto latest = timed.origin ? timed.origin : detail::project_slot(
            output.next_frame, output.next_time.latest, timed.wall_anchor, negotiated.rate);
        if (output.quality == PresentationQuality::Exact && !timed.origin && earliest)
        {
            if (output.next_time.earliest >= timed.wall_anchor)
                timed.origin = earliest;
            else
            {
                // An integer timestamp identifies the first microsecond of its slot.
                const auto rounded = detail::project_slot(output.next_frame,
                    output.next_time.earliest + 1, timed.wall_anchor, negotiated.rate);
                if (rounded && rounded->frame == earliest->frame)
                    timed.origin = earliest;
            }
        }
        const auto &fixed = timed.origin;
        const auto lower = fixed ? fixed : earliest;
        const auto upper = fixed ? fixed : latest;
        const auto tentative = lower ? lower->at(output.next_frame) : std::nullopt;
        const auto possible = upper ? upper->at(output.next_frame) : std::nullopt;
        const auto proven = fixed ? fixed : detail::project_slot(output.next_frame,
            std::min(output.observed_at, output.next_time.earliest), timed.wall_anchor, negotiated.rate);
        const auto offset = proven ? proven->at(output.next_frame) : std::nullopt;

        std::lock_guard exchange_guard(job.sync->exchange);
        while (timed.count)
        {
            auto &span = timed.intervals[timed.head];
            if (offset && *offset >= span.clock_frame)
            {
                const auto confirmed = span.begin +
                    std::min(*offset - span.clock_frame, span.end - span.begin);
                if (confirmed > span.cursor)
                {
                    job.status.skipped_frames += confirmed - span.cursor;
                    span.cursor = confirmed;
                }
            }
            discard_timed_prefix(job, index, span.cursor);
            if (span.cursor == span.end)
            {
                timed.finish_front();
                continue;
            }
            const auto next = span.clock_frame + (span.cursor - span.begin);
            const auto gap_before = [slot = output.next_frame, next](const detail::SlotAnchor &anchor) {
                const auto prefix = std::max(anchor.frame, slot) - slot;
                const auto offset = anchor.at(slot).value_or(0);
                const auto rest = next - std::min(next, offset);
                return prefix + std::min(rest, UINT64_MAX - prefix);
            };
            // Speech can fill only slots before the earliest plausible timed boundary.
            const auto safe_gap = batch.exclusive_job == max_workers && upper ? gap_before(*upper) : 0;
            size_t padding = 0;
            if (output.padding_capacity && lower && (!tentative || *tentative < next))
            {
                const auto gap = gap_before(*lower);
                if (gap >= output.padding_capacity)
                {
                    batch.frames = std::min<uint64_t>(batch.frames, safe_gap);
                    batch.guarded_gap = true;
                    return;
                }
                padding = static_cast<size_t>(gap);
            }
            if (!padding && (!possible || *possible < next))
            {
                batch.frames = std::min<uint64_t>(batch.frames, safe_gap);
                batch.guarded_gap = true;
                return;
            }
            const auto scheduled = std::max(next, tentative.value_or(next));
            const auto skip = scheduled - next;
            const auto remaining = span.end - span.cursor;
            if (skip >= remaining)
            {
                batch.frames = 0;
                return;
            }
            batch.frames = std::min<uint64_t>(batch.frames, remaining - skip);
            if (output.contiguous <= padding || timed.fifo_end != span.cursor || skip >= job.ready_frames)
            {
                batch.frames = std::min<uint64_t>(batch.frames, safe_gap);
                batch.guarded_gap = true;
                return;
            }
            const size_t skipped = static_cast<size_t>(skip);
            const size_t input = (job.ready_offset + skipped) % job.capacity_frames;
            batch.frames = std::min({batch.frames, output.contiguous - padding,
                                     job.ready_frames - skipped, job.capacity_frames - input});
            batch.inputs[index] = job.samples + input * negotiated.channels;
            batch.contributors[job.lane] = {lanes[job.lane].registration, job.intent.generation};
            batch.compatible_gap = std::min<uint64_t>(padding, safe_gap);
            const auto slot = output.next_frame + padding;
            batch.timed = TimedOffer{timed.key, route.epoch, span.transport_begin, skipped,
                                     padding, slot, fixed.value_or(detail::SlotAnchor{slot, scheduled})};
            job.gain_ramp.retarget(job.status.gain, gain_ramp_frames);
            return;
        }
        if (timed.sealed)
            retire(lanes[job.lane], Terminal::Completed);
    }

    MixBatch select_mix(const OutputClock &output_clock) noexcept
    {
        std::lock_guard guard(sync.lock);
        if (closing || !sink_active || sink_closing || discard_requested ||
            route.error != Error::None)
            return {};

        if (lease.state == ReservationState::Held && lease.policy == ReservationPolicy::Exclusive)
        {
            const auto &lane = lanes[lease.token._client._slot];
            if (lane.job == no_job || lane.paused)
                return {};
            auto &job = jobs[lane.job];
            if (job.retirement || !job.intent.timed)
                return {};
            MixBatch batch;
            batch.exclusive_job = lane.job;
            // The guarded sink bounds writes by real ring capacity. Waiting for
            // another ordinary playback quantum can leave an available slot empty.
            batch.frames = config.block_frames;
            select_timed(job, lane.job, batch, output_clock);
            if (!batch.timed || !batch.frames)
                return {};
            master_ramp.retarget(route.master_gain, gain_ramp_frames);
            return batch;
        }

        const Tick now = clock->now();
        accrue_render_credit(now);
        if (!quantum_left)
        {
            if (render_credit < quantum_cost())
                return {};
            quantum_left = config.block_frames;
        }

        const bool prime_expired = initial_mix_until && now >= initial_mix_until;
        bool continuing = false;
        Tick waiting_for_prime = 0;
        bool any_samples = false;
        bool ready_speech = false;
        MixBatch batch;
        batch.frames = quantum_left;
        for (size_t index = 0; index < jobs.size(); ++index)
        {
            auto &job = jobs[index];
            if (job.lane == max_clients || job.retirement || lanes[job.lane].paused)
                continue;
            if (job.intent.timed)
            {
                select_timed(job, index, batch, output_clock);
                if (batch.inputs[index])
                    any_samples = continuing = true;
                continue;
            }
            const auto lane = lanes[job.lane].kind;
            const auto prebuffer = config.prebuffer_for(lane);
            std::lock_guard exchange_guard(job.sync->exchange);
            any_samples |= job.ready_frames != 0;
            continuing |= job.primed && job.status.submitted_frames &&
                          (job.ready_frames || !job.input_ended);
            if (!job.primed)
            {
                if (job.ready_frames && !job.prime_until)
                    job.prime_until = deadline_after(*clock, prebuffer);
                job.primed = job.ready_frames &&
                             (job.input_ended || job.ready_frames >= job.prime_frames ||
                              now >= job.prime_until || prime_expired);
                if (!job.primed)
                {
                    if (!job.input_ended)
                        waiting_for_prime = std::max(waiting_for_prime, prebuffer);
                    continue;
                }
            }
            if (!job.ready_frames)
            {
                if (!job.input_ended)
                {
                    // A normal refill may use the time remaining in the current render lead.
                    if (render_credit < quantum_cost())
                        return {};
                    batch.underruns[index] = true;
                }
                continue;
            }
            batch.frames = std::min({batch.frames, job.ready_frames,
                                     job.capacity_frames - job.ready_offset});
            batch.inputs[index] = job.samples + job.ready_offset * negotiated.channels;
            batch.contributors[job.lane] = {lanes[job.lane].registration, job.intent.generation};
            ready_speech |= config.speech_prebuffer && lane == LaneClass::Speech;
            job.gain_ramp.retarget(job.status.gain, gain_ramp_frames);
        }
        if (!any_samples)
        {
            initial_mix_until = 0;
            return {};
        }
        if (!continuing && !ready_speech && waiting_for_prime)
        {
            if (!initial_mix_until)
                initial_mix_until = deadline_after(*clock, waiting_for_prime);
            if (now < initial_mix_until)
                return {};
        }
        if (std::none_of(batch.inputs.begin(), batch.inputs.end(),
                         [](const auto *input) { return input != nullptr; }))
            return {};
        if (batch.timed && batch.compatible_gap &&
            std::count_if(batch.inputs.begin(), batch.inputs.end(),
                          [](const auto *input) { return input != nullptr; }) > 1)
        {
            // Compatible contributors can fill the gap before the scheduled PCM.
            const auto lane = batch.timed->key.client._slot;
            batch.inputs[lanes[lane].job] = nullptr;
            batch.contributors[lane] = {};
            batch.frames = std::min(batch.frames, batch.compatible_gap);
            batch.timed.reset();
            batch.guarded_gap = true;
        }
        master_ramp.retarget(route.master_gain, gain_ramp_frames);
        return batch;
    }

    ConstPcmBuffer mix(const MixBatch &batch) noexcept
    {
        const auto samples = batch.frames * negotiated.channels;
        if (batch.exclusive_job != max_workers && master_ramp.at_unity() &&
            jobs[batch.exclusive_job].gain_ramp.at_unity())
            return {negotiated, {batch.inputs[batch.exclusive_job], samples}};
        mixer.clear(samples);
        for (size_t index = 0; index < batch.inputs.size(); ++index)
            if (const auto *input = batch.inputs[index])
                mixer.add({negotiated, {input, samples}}, jobs[index].gain_ramp);
        mixer.output({negotiated, std::span(output).first(samples)}, master_ramp);
        return {negotiated, {output.data(), samples}};
    }

    void consume(const MixBatch &batch, size_t accepted) noexcept
    {
        accrue_render_credit(clock->now());
        render_credit -= std::min<Tick>(render_credit, accepted * ticks_per_second);
        quantum_left = batch.exclusive_job == max_workers ? quantum_left - accepted : 0;
        initial_mix_until = 0;
        master_ramp.advance(accepted);
        const auto end = batch.exclusive_job == max_workers ? batch.inputs.size() : batch.exclusive_job + 1;
        for (size_t index = batch.exclusive_job == max_workers ? 0 : batch.exclusive_job; index < end; ++index)
        {
            auto &job = jobs[index];
            if (batch.underruns[index])
            {
                job.primed = false;
                job.prime_until = 0;
            }
            if (!batch.inputs[index])
                continue;
            job.gain_ramp.advance(accepted);
            {
                std::lock_guard guard(job.sync->exchange);
                const size_t consumed = accepted +
                    (job.intent.timed && batch.timed ? batch.timed->skipped : 0);
                job.ready_frames -= consumed;
                job.ready_offset = (job.ready_offset + consumed) % job.capacity_frames;
            }
            runtime->wake(index);
        }
    }

    void record_mix(const MixBatch &batch, size_t accepted, [[maybe_unused]] const OutputClock &offer) noexcept
    {
        route.accepted_frames += accepted;
        const PresentationSpan span{route.accepted_frames, batch.contributors};
        const auto end = batch.exclusive_job == max_workers ? batch.inputs.size() : batch.exclusive_job + 1;
        for (size_t index = batch.exclusive_job == max_workers ? 0 : batch.exclusive_job; index < end; ++index)
        {
            if (!batch.inputs[index])
                continue;
            auto &job = jobs[index];
            auto &lane = lanes[job.lane];
            if (job.intent.timed && batch.timed && timed.key == batch.timed->key &&
                timed.route_epoch == batch.timed->epoch && timed.count &&
                timed.intervals[timed.head].transport_begin == batch.timed->span)
            {
                auto &receipt = timed.intervals[timed.head];
                receipt.cursor += batch.timed->skipped + accepted;
                if (!receipt.submitted)
                    receipt.first_slot = batch.timed->slot;
                receipt.last_slot = batch.timed->slot + accepted - 1;
                receipt.submitted += accepted;
                job.status.skipped_frames += batch.timed->skipped;
                receipt.route_end = route.accepted_frames;
                timed.fifo_end += batch.timed->skipped + accepted;
                timed.submitted_end = route.accepted_frames;
                if (!timed.origin)
                    timed.origin = batch.timed->anchor;
                if (receipt.cursor == receipt.end)
                    timed.finish_front();
            }
            record_handoff(job.lane, batch.contributors[job.lane]);
            {
                std::lock_guard exchange_guard(job.sync->exchange);
                job.status.produced_frames = job.produced_frames;
                job.status.queued_frames = job.ready_frames;
            }
            job.status.submitted_frames += accepted;
            auto &position = job.status.presentation;
            position.epoch = route.epoch;
            position.submitted_end = span.end;
            position.quality = route.presentation.quality;
            if (position.quality != PresentationQuality::Unknown)
            {
                position.tail = FenceResult::Pending;
                if (lane.paused || job.retirement)
                    request_tail_prime(position);
            }
            if (job.intent.generation != lane.current.generation)
                continue;
            if (job.retirement)
                lane.current.status = job.status;
            else
            {
                job.observe_native();
                job.status.state = lane.paused ? State::Paused : State::Running;
                lane.current.status = job.status;
            }
            ++lane.revision;
        }
        if (route.presentation.quality != PresentationQuality::Unknown)
        {
            const size_t tail = (span_head + span_count + spans.size() - 1) % spans.size();
            if (span_count && spans[tail].contributors == span.contributors)
                spans[tail].end = span.end;
            else
            {
                spans[(span_head + span_count) % spans.size()] = span;
                ++span_count;
            }
            route.unresolved = FenceResult::Pending;
        }
    }

    template <typename Apply>
    void update_generation(size_t index, Contributor contributor, Apply apply) noexcept
    {
        auto &lane = lanes[index];
        if (!contributor.generation || lane.registration != contributor.registration)
            return;
        if (lane.job != no_job && jobs[lane.job].intent.generation == contributor.generation)
            apply(jobs[lane.job].status.presentation);
        if (lane.current.generation == contributor.generation)
        {
            apply(lane.current.status.presentation);
            ++lane.revision;
        }
        else
            for (auto &record : lane.history)
                if (record.generation == contributor.generation)
                {
                    apply(record.status.presentation);
                    ++lane.revision;
                }
    }

    void advance_presentation(const SinkPresentation &observation, Tick observed_at) noexcept
    {
        const auto end = observation.presented_end;
        auto cursor = route.presentation.presented_end;
        const auto lower = route.presentation.time ? route.presentation.time->earliest : route_started_at;
        while (cursor < end && span_count)
        {
            const auto &span = spans[span_head];
            const auto next = std::min(end, span.end);
            for (size_t index = 0; index < lanes.size(); ++index)
                update_generation(index, span.contributors[index],
                    [cursor, next, end, lower, observed_at, &observation](SessionPresentation &position)
                    {
                        position.presented_frames += next - cursor;
                        position.presented_end = next;
                        position.observed_at = observed_at;
                        position.time = observation.time;
                        if (position.time && next != end)
                            position.time->earliest = lower;
                        if (next == position.submitted_end)
                            position.tail = FenceResult::Presented;
                    });
            cursor = next;
            if (cursor == span.end)
            {
                span_head = (span_head + 1) % spans.size();
                --span_count;
            }
        }
        route.unresolved = span_count ? FenceResult::Pending : FenceResult::Presented;
    }

    void invalidate_presentation(FenceResult result) noexcept
    {
        if (!span_count)
            return;
        const auto invalidate = [this, result](SessionPresentation &position)
        {
            if (position.epoch == route.epoch && position.tail == FenceResult::Pending)
                position.tail = result;
        };
        while (span_count)
        {
            const auto &span = spans[span_head];
            for (size_t index = 0; index < lanes.size(); ++index)
                update_generation(index, span.contributors[index], invalidate);
            span_head = (span_head + 1) % spans.size();
            --span_count;
        }
        route.unresolved = result;
        presentation_sealed = true;
    }

    void resolve_drains() noexcept
    {
        for (auto &lane : lanes)
        {
            if (!lane.draining)
                continue;
            const auto &position = lane.current.status.presentation;
            if (position.tail == FenceResult::Pending)
                continue;
            auto result = *lane.draining;
            if (position.tail != FenceResult::Presented)
                result = {Terminal::Failed, Error::Output, {}};
            else if (presentation_bound(position) > lane.drain_until)
                result = {Terminal::Failed, Error::Timeout, {}};
            lane.draining.reset();
            lane.request.reset();
            lane.finish(lane.current.generation, lane.current.status, result);
            adjust(lane);
        }
    }

    void presentation_failed(Error error) noexcept
    {
        invalidate_presentation(FenceResult::OutputError);
        if (route.error == Error::None)
            fail_route(error);
    }

    void observe_presentation() noexcept
    {
        const auto observed = sink->presentation();
        std::lock_guard guard(sync.lock);
        if (!sink_active || presentation_sealed)
            return;
        if (!negotiated.rate || observed.quality == PresentationQuality::Unknown)
        {
            if (observed.error != Error::None)
                presentation_failed(observed.error);
            return;
        }
        const auto &previous = route.presentation;
        if (previous.quality == PresentationQuality::Unknown && route.accepted_frames)
        {
            if (observed.error != Error::None)
                presentation_failed(observed.error);
            return;
        }
        const auto now = clock->now();
        if ((previous.quality != PresentationQuality::Unknown &&
             observed.quality != previous.quality) ||
            observed.presented_end < previous.presented_end ||
            observed.device_end < previous.device_end ||
            observed.presented_end > observed.device_end || observed.device_end > route.accepted_frames ||
            (observed.presented_end && observed.quality == PresentationQuality::Estimated &&
             !observed.time) ||
            (observed.time && (!observed.presented_end ||
                observed.time->earliest > observed.time->latest ||
                observed.time->latest < route_started_at || observed.time->latest > now ||
                (previous.time && observed.time->latest < previous.time->latest))) ||
            (previous.time && observed.presented_end == previous.presented_end &&
             observed.time != previous.time))
        {
            presentation_failed(observed.error == Error::None ? Error::Output : observed.error);
            return;
        }
        if (observed.device_end > previous.device_end || observed.presented_end > previous.presented_end)
            pressure_until = 0;
        if (observed.presented_end > previous.presented_end && span_count)
            advance_presentation(observed, now);
        route.presentation = observed;
        resolve_drains();
        if (observed.error != Error::None)
            presentation_failed(observed.error);
    }

    void finish_drains() noexcept
    {
        bool prime;
        {
            std::lock_guard guard(sync.lock);
            resolve_drains();
            if (closing || discard_requested || sink_closing || route.error != Error::None)
                return;
            prime = prime_through > route.presentation.presented_end;
            prime_through = 0;
            for (auto &lane : lanes)
            {
                if (lane.draining && clock->now() >= lane.drain_until)
                {
                    // Close can still establish physical presentation after a drain timeout.
                    fail_route(Error::Timeout);
                    return;
                }
            }
        }
        if (prime)
            sink->prime_tail();
    }

    bool ledger_can_append(const MixBatch &batch) const noexcept
    {
        return span_count < spans.size() ||
               spans[(span_head + span_count - 1) % spans.size()].contributors == batch.contributors;
    }

    void render() noexcept
    {
        if (sink->fault() != Error::None)
        {
            observe_presentation();
            return;
        }
        // Selection commits the offer. Ready buffers stay borrowed until the sink returns.
        OutputClock output_clock;
        OutputClock timing_evidence;
        bool timed_active = false;
        if (sink->supports_timed_output())
        {
            std::lock_guard guard(sync.lock);
            timed_active = !timed.stopped && timed.route_epoch && timed.route_epoch == route.epoch;
        }
        if (timed_active)
        {
            output_clock = sink->output_clock();
            const auto error = accept_output_clock(output_clock, timing_evidence);
            if (error != Error::None)
            {
                observe_presentation();
                std::lock_guard guard(sync.lock);
                if (error == Error::Timeout && timed.key.generation)
                {
                    auto &lane = lanes[timed.key.client._slot];
                    retire(lane, Terminal::Failed, error);
                    stop_timing();
                }
                else if (error != Error::Timeout)
                    presentation_failed(error);
                return;
            }
        }
        auto batch = select_mix(timing_evidence);
        if (!batch.frames)
        {
            pressure_until = 0;
            write_until = 0;
            return;
        }
        if (!ledger_can_append(batch))
        {
            write_until = 0;
            std::lock_guard guard(sync.lock);
            if (closing || discard_requested || sink_closing)
                return;
            if (!pressure_until)
            {
                pressure_until = deadline_after(*clock, config.sink_timeout);
                prime_through = route.accepted_frames;
            }
            else if (clock->now() >= pressure_until)
                fail_route(Error::Timeout);
            return;
        }
        pressure_until = 0;
        if (!write_until)
            write_until = deadline_after(*clock, config.sink_timeout);
        const auto samples = mix(batch);
        const Operation operation{*clock, sync.route_cancel, write_until};
        if (operation.expired())
        {
            std::lock_guard guard(sync.lock);
            if (!closing && !discard_requested)
                fail_route(Error::Timeout);
            return;
        }
        bool holds_publication = false;
        if (timed_active && !batch.timed && !batch.guarded_gap)
        {
            std::lock_guard guard(sync.lock);
            // Publishing into an empty schedule must serialize with a speech-only offer.
            if (timed.count)
                return;
            timed_publication_held = holds_publication = true;
        }
        if (batch.timed)
            output_clock.padding = batch.timed->padding;
        // After a rejected timed offer, reselect with a fresh clock on the next
        // render pass. An unguarded speech write could take a still-usable slot.
        output_clock.compatible_prefix = batch.guarded_gap;
        const auto written = batch.timed || batch.guarded_gap
            ? sink->write_timed(samples, output_clock, operation) : sink->write(samples, operation);
        const bool valid = written.frames <= batch.frames &&
                           (written.kind != WriteKind::WouldBlock || written.frames == 0);
        const size_t accepted = valid ? written.frames : 0;
        const bool expired = operation.expired();
        if (accepted)
        {
            write_until = 0;
            consume(batch, accepted);
        }

        if (accepted)
        {
            std::lock_guard guard(sync.lock);
            record_mix(batch, accepted, output_clock);
        }
        if (!valid || written.kind == WriteKind::Failure ||
            (written.kind == WriteKind::Progress && written.frames == 0))
        {
            observe_presentation();
            std::lock_guard guard(sync.lock);
            if (route.error == Error::None &&
                !(closing && written.error == Error::Closed))
                fail_route(written.error == Error::None ? Error::Output : written.error);
        }
        else if (expired)
        {
            std::lock_guard guard(sync.lock);
            if (!closing && !discard_requested)
                fail_route(Error::Timeout);
        }
        if (holds_publication)
        {
            std::lock_guard guard(sync.lock);
            timed_publication_held = false;
        }
    }

    Error accept_output_clock(const OutputClock &sample, OutputClock &evidence) noexcept
    {
        std::lock_guard guard(sync.lock);
        if (timed.stopped || timed.route_epoch != route.epoch)
            return Error::None;
        if (sample.quality == PresentationQuality::Unknown)
        {
            if (timed.count && !clock_until)
                clock_until = deadline_after(*clock, config.sink_timeout);
            if (clock_until && clock->now() >= clock_until)
                return Error::Timeout;
            return Error::None;
        }
        if ((sample.contiguous && sample.contiguous - 1 > UINT64_MAX - sample.next_frame) ||
            sample.next_time.earliest > sample.next_time.latest ||
            (sample.quality == PresentationQuality::Exact &&
             sample.next_time.earliest != sample.next_time.latest) ||
            sample.elapsed_frames > sample.next_frame || sample.observed_at > clock->now() ||
            (timed_clock.quality != PresentationQuality::Unknown &&
             (sample.elapsed_frames < timed_clock.elapsed_frames ||
              sample.next_frame < timed_clock.next_frame || sample.observed_at < timed_clock.observed_at ||
              sample.next_time.latest < timed_clock.next_time.earliest ||
              (sample.next_frame == timed_clock.next_frame &&
               sample.next_time.earliest > timed_clock.next_time.latest))))
            return Error::Output;
        const bool progress = timed_clock.quality == PresentationQuality::Unknown ||
            sample.elapsed_frames > timed_clock.elapsed_frames ||
            sample.next_frame > timed_clock.next_frame;
        if (sample.next_frame > timed_clock.next_frame)
            write_until = 0;
        evidence = sample;
        if (timed_clock.quality != PresentationQuality::Unknown &&
            sample.next_frame == timed_clock.next_frame)
        {
            evidence.next_time.earliest = std::max(sample.next_time.earliest, timed_clock.next_time.earliest);
            evidence.next_time.latest = std::min(sample.next_time.latest, timed_clock.next_time.latest);
            if (timed_clock.quality == PresentationQuality::Exact)
                evidence.quality = PresentationQuality::Exact;
        }
        timed_clock = evidence;
        if (progress || !timed.count)
            clock_until = 0;
        else if (!clock_until)
            clock_until = deadline_after(*clock, config.sink_timeout);
        else if (clock->now() >= clock_until)
            return Error::Timeout;
        return Error::None;
    }

    void close_if_needed() noexcept
    {
        {
            std::lock_guard guard(sync.lock);
            if (!sink_active)
                return;
            if (!sink_closing && !closing && !discard_requested && route.error == Error::None &&
                (used.media.sessions || used.speech.sessions))
                return;
            sink_closing = true;
        }
        // Closing must run even when shutdown has cancelled normal route writes.
        if (!close_until)
            close_until = deadline_after(*clock, config.sink_timeout);
        const Operation operation{*clock, sync.discard, close_until};
        const auto result = sink->close(operation);
        observe_presentation();
        std::lock_guard guard(sync.lock);
        if (result == SinkClose::Quiet || result == SinkClose::Discarded || result == SinkClose::TimedOut)
        {
            if (result == SinkClose::Discarded || (result == SinkClose::TimedOut && span_count))
            {
                ++route.discarded_tails;
                invalidate_presentation(FenceResult::Invalidated);
            }
            if (route.error == Error::None && !discard_requested &&
                (result == SinkClose::TimedOut || result == SinkClose::Discarded))
                fail_route(Error::Timeout);
            else if (result == SinkClose::Quiet && span_count)
            {
                presentation_failed(Error::Output);
            }
            sink_active = false;
            sink_closing = false;
            close_until = 0;
            write_until = 0;
            pressure_until = 0;
            sink_quarantined = false;
            discard_requested = false;
            sync.discard.store(false);
            negotiated = {};
            timed_clock = {};
            return;
        }
        if (result == SinkClose::Failure || clock->now() >= close_until)
        {
            sink_quarantined = true;
            if (route.error == Error::None &&
                (result == SinkClose::Failure || !discard_requested))
                fail_route(result == SinkClose::Failure ? Error::Output : Error::Timeout);
        }
    }


    const Domain &owner;
    uint64_t instance;
    Config config;
    Adapters adapters;
    Runtime *runtime;
    std::unique_ptr<Clock> clock;
    std::unique_ptr<Sink> sink;
    Sync &sync;
    std::array<Lane, max_clients> lanes{};
    std::array<Job, max_workers> jobs{};
    Mixer mixer;
    Mixer::Ramp master_ramp;
    uint32_t gain_ramp_frames = 0;
    Tick initial_mix_until = 0;
    Tick measured_at = 0;
    Tick credit_elapsed_cap = 0;
    Tick render_credit = 0;
    size_t quantum_left = 0;
    std::array<int16_t, max_block_samples> output{};
    Usage used{};
    RouteStatus route{};
    RouteLease lease;
    uint64_t lease_generation = 0;
    detail::TimedSchedule timed;
    bool timed_publication_held = false;
    OutputClock timed_clock;
    Tick clock_until = 0;
    std::optional<Tick> saved_transport;
    bool transport_paused = false;
    uint64_t paused_epoch = 0;
    uint64_t paused_end = 0;
    Contributor paused_job;
    Tick pause_until = 0;
    std::atomic<bool> pause_pending{false};
    std::array<std::array<CommittedContribution, 2>, max_clients> committed{};
    // The coordinator backpressures before this task-only ledger can overwrite an entry.
    std::array<PresentationSpan, 64> spans{};
    size_t span_head = 0;
    size_t span_count = 0;
    Format negotiated;
    uint64_t prime_through = 0;
    bool discard_requested = false;
    bool presentation_sealed = false;
    bool closing = false;
    bool sink_active = false;
    bool sink_closing = false;
    bool sink_quarantined = false;
    Tick close_until = 0;
    Tick write_until = 0;
    Tick pressure_until = 0;
    Tick route_started_at = 0;
};

Domain::Domain(uint64_t instance, const Config &config, Adapters adapters,
               std::unique_ptr<Runtime> runtime, std::unique_ptr<Clock> clock,
               std::unique_ptr<Sink> sink) noexcept
    : _impl(nullptr, Release{})
{
    if (!runtime || !clock || !sink || !instance || adapters.codecs.size() > max_codecs)
        return;
    const size_t sessions = static_cast<size_t>(config.media.sessions) + config.speech.sessions;
    const size_t capacity = runtime->capacity();
    if (sessions == 0 || sessions > capacity || capacity > max_workers ||
        !valid_format(config.output, config.block_frames) || !config.startup_timeout ||
        !config.read_timeout || !config.retire_timeout || !config.sink_timeout ||
        config.master_gain.permille > Gain::unity || !config.prebuffer ||
        config.prebuffer > ticks_per_second || config.speech_prebuffer > ticks_per_second ||
        pcm_bytes(config, LaneClass::Media) > UINT32_MAX ||
        pcm_bytes(config, LaneClass::Speech) > UINT32_MAX)
        return;
    const size_t runtime_bytes = runtime->standing_internal_bytes();
    const auto control = control_memory(*runtime);
    if (config.standing_internal_budget < control.internal ||
        runtime_bytes > config.standing_internal_budget - control.internal ||
        config.standing_psram_budget < control.psram)
    {
        _initialization = Error::Capacity;
        return;
    }
    auto *internal = runtime->allocate_control(control.internal);
    if (!internal)
    {
        _initialization = Error::Allocation;
        return;
    }
    auto *storage = control.psram
        ? runtime->allocate_external_control(control.psram)
        : static_cast<unsigned char *>(internal) + control.internal - sizeof(Impl);
    if (!storage)
    {
        runtime->release_control(internal);
        _initialization = Error::Allocation;
        return;
    }
    auto &sync = *new (internal) Impl::Sync();
    std::unique_ptr<Impl, Release> impl(
        new (storage) Impl(*this, instance, config, adapters, *runtime, std::move(clock),
                           std::move(sink), sync, runtime_bytes + control.internal),
        Release{runtime.get()});
    _initialization = impl->start();
    if (_initialization != Error::None)
        return;
    _runtime = std::move(runtime);
    _impl = std::move(impl);
}

Domain::~Domain() = default;

void Domain::Release::operator()(Impl *impl) const noexcept
{
    auto *sync = &impl->sync;
    impl->~Impl();
    sync->~Sync();
    if (runtime->external_control())
        runtime->release_control(impl);
    runtime->release_control(sync);
}

size_t Domain::control_bytes() noexcept
{
    constexpr size_t offset = (sizeof(Impl::Sync) + alignof(Impl) - 1) & ~(alignof(Impl) - 1);
    return offset + sizeof(Impl);
}

Domain::ControlMemory Domain::control_memory(const Runtime &runtime) noexcept
{
    if (runtime.external_control())
        return {sizeof(Impl::Sync), sizeof(Impl)};
    return {control_bytes(), 0};
}

Error Domain::initialization() const noexcept { return _initialization; }

Admin Domain::authority() const noexcept
{
    Admin admin;
    if (initialization() == Error::None)
    {
        admin._domain = this;
        admin._instance = _impl->instance;
    }
    return admin;
}

Registration Domain::register_client(Admin admin, LaneClass kind) noexcept
{
    if (initialization() != Error::None || !_impl->authorized(admin))
        return {Error::Unauthorized, {}};
    std::lock_guard guard(_impl->sync.lock);
    if (_impl->closing)
        return {Error::Closed, {}};
    for (size_t index = 0; index < _impl->lanes.size(); ++index)
    {
        auto &lane = _impl->lanes[index];
        if (lane.registered || lane.charged || lane.registration == UINT64_MAX)
            continue;
        const auto registration = lane.registration + 1;
        lane = {};
        lane.registered = true;
        lane.registration = registration;
        lane.kind = kind;
        Client client;
        client._domain = this;
        client._instance = _impl->instance;
        client._registration = registration;
        client._slot = index;
        return {Error::None, client};
    }
    return {Error::Capacity, {}};
}

Error Domain::revoke(Admin admin, Client client) noexcept
{
    if (initialization() != Error::None || !_impl->authorized(admin))
        return Error::Unauthorized;
    std::lock_guard guard(_impl->sync.lock);
    auto *lane = _impl->lookup(client);
    if (!lane)
        return Error::Unauthorized;
    if (_impl->lease.state != ReservationState::Invalid && _impl->lease.token._client == client)
    {
        if (_impl->lease.state != ReservationState::Releasing)
            _impl->start_handoff(ReservationState::Releasing);
        _impl->stop_timing();
    }
    lane->registered = false;
    _impl->cancel_pending(*lane, Terminal::Revoked);
    _impl->retire(*lane, Terminal::Revoked);
    _impl->adjust(*lane);
    return Error::None;
}

Error Domain::request_shutdown(Admin admin) noexcept
{
    if (initialization() != Error::None || !_impl->authorized(admin))
        return Error::Unauthorized;
    std::lock_guard guard(_impl->sync.lock);
    _impl->closing = true;
    _impl->stop_timing();
    _impl->lease.state = ReservationState::Invalid;
    _impl->sync.handoff_pending.store(false);
    _impl->sync.route_cancel.store(true);
    for (auto &lane : _impl->lanes)
    {
        _impl->cancel_pending(lane, Terminal::Shutdown);
        _impl->retire(lane, Terminal::Shutdown);
        _impl->adjust(lane);
    }
    return Error::None;
}

Error Domain::discard_output(Admin admin) noexcept
{
    if (initialization() != Error::None || !_impl->authorized(admin))
        return Error::Unauthorized;
    std::lock_guard guard(_impl->sync.lock);
    if (_impl->closing)
        return Error::Closed;
    if (const auto position = _impl->timed.position(_impl->clock->now()))
        _impl->saved_transport = position;
    _impl->stop_timing();
    for (auto &lane : _impl->lanes)
    {
        _impl->cancel_pending(lane, Terminal::Stopped);
        _impl->retire(lane, Terminal::Stopped);
        _impl->adjust(lane);
    }
    if (_impl->sink_active)
    {
        _impl->discard_requested = true;
        _impl->sync.discard.store(true);
    }
    return Error::None;
}

Reservation Domain::reserve_output(Admin admin, Client client, ReservationPolicy policy) noexcept
{
    if (initialization() != Error::None || !_impl->authorized(admin))
        return {Error::Unauthorized, {}};
    std::lock_guard guard(_impl->sync.lock);
    if (!_impl->lookup(client))
        return {Error::Unauthorized, {}};
    if (_impl->closing)
        return {Error::Closed, {}};
    if (_impl->lease.state != ReservationState::Invalid || _impl->discard_requested)
        return {Error::Busy, {}};
    if (_impl->lease_generation == UINT64_MAX)
        return {Error::Capacity, {}};
    if (policy != ReservationPolicy::Exclusive && policy != ReservationPolicy::AllowSpeech)
        return {Error::Invalid, {}};
    if (policy == ReservationPolicy::AllowSpeech && !_impl->sink->supports_timed_speech())
        return {Error::Unsupported, {}};
    Lease token;
    token._client = client;
    token._generation = ++_impl->lease_generation;
    _impl->lease = {token, policy};
    _impl->start_handoff(ReservationState::Pending);
    _impl->saved_transport.reset();
    _impl->transport_paused = false;
    _impl->pause_pending.store(false);
    for (size_t index = 0; index < _impl->lanes.size(); ++index)
    {
        if (_impl->allows(index) && index != client._slot)
            continue;
        auto &lane = _impl->lanes[index];
        _impl->cancel_pending(lane, Terminal::Preempted);
        _impl->retire(lane, Terminal::Preempted);
        _impl->adjust(lane);
    }
    return {Error::None, token};
}

TransportStatus Domain::transport_status(Lease lease) const noexcept
{
    if (!_impl)
        return {};
    std::lock_guard guard(_impl->sync.lock);
    if (_impl->lease.token != lease || _impl->lease.state == ReservationState::Invalid)
        return {};
    const auto position = _impl->timed.position(_impl->clock->now());
    const auto &timed = _impl->timed;
    const auto native_rate = _impl->lanes[lease._client._slot].current.status.native_format.rate;
    auto native = detail::scale_position(timed.fifo_end, native_rate, _impl->negotiated.rate);
    if (native && timed.key.generation && *native <= UINT64_MAX - timed.native_start)
        *native += timed.native_start;
    else
        native.reset();
    return {_impl->lease.state, _impl->sink_active ? _impl->route.epoch : 0,
            _impl->negotiated, _impl->timed_clock, position ? position : _impl->saved_transport,
            timed.key, timed.fifo_end, native, _impl->lease.error,
            lease._client._registration, lease._generation};
}

std::optional<TimedSpanResult> Domain::timed_span_result(Lease lease, Key key,
                                                       Tick transport_begin) const noexcept
{
    if (!_impl)
        return {};
    std::lock_guard guard(_impl->sync.lock);
    if (!key.generation || _impl->lease.token != lease || key.client != lease._client ||
        !_impl->lookup(lease._client))
        return {};
    return _impl->timed.result(key, transport_begin);
}

Admission Domain::prepare_timed(Lease lease, const Request &request, uint64_t native_start) noexcept
{
    if (!_impl)
        return {Error::Closed, {}};
    std::lock_guard guard(_impl->sync.lock);
    if (!_impl->lookup(lease._client) || _impl->lease.token != lease ||
        _impl->lease.state == ReservationState::Invalid)
        return {Error::Stale, {}};
    if (_impl->lease.state != ReservationState::Held || _impl->discard_requested ||
        _impl->sink_closing || _impl->timed.stopped)
        return {Error::Busy, {}};
    if (_impl->transport_paused && !_impl->boundary_safe(_impl->paused_epoch, _impl->paused_end))
        return {Error::Busy, {}};
    if (_impl->route.error != Error::None)
        return {_impl->route.error, {}};
    if (!_impl->sink->supports_timed_output() || request.use != StreamUse::Finite)
        return {Error::Unsupported, {}};
    auto &lane = _impl->lanes[lease._client._slot];
    if (lane.charged)
        return {Error::Busy, {}};
    if (lane.current.generation == UINT64_MAX)
        return {Error::Capacity, {}};
    Intent intent;
    if (const auto error = _impl->describe(request, lane.kind, intent); error != Error::None)
        return {error, {}};
    intent.timed = true;
    if (native_start)
        intent.start_frame = native_start;
    const auto admission = _impl->enqueue(lane, lease._client, intent, Terminal::Replaced);
    if (admission.error == Error::None)
    {
        _impl->timed.reset();
        _impl->transport_paused = false;
        _impl->pause_pending.store(false);
        _impl->timed.key = admission.key;
        _impl->timed.native_start = native_start;
    }
    return admission;
}

Error Domain::publish(Lease lease, Key key, const TimedSpan &span) noexcept
{
    if (!_impl)
        return Error::Closed;
    std::lock_guard guard(_impl->sync.lock);
    if (!key.generation || _impl->lease.token != lease || _impl->timed.key != key || _impl->timed.stopped ||
        _impl->lease.state != ReservationState::Held)
        return Error::Stale;
    const auto &lane = _impl->lanes[lease._client._slot];
    if (lane.current.status.terminal)
        return Error::Stale;
    const auto native = lane.current.status.native_format.rate;
    if (_impl->timed_publication_held || !native || !_impl->negotiated.rate)
        return Error::Busy;
    if (!_impl->sink->accepts_timed_format(lane.current.status.native_format, _impl->negotiated))
        return Error::Unsupported;
    return _impl->timed.append(span, native, _impl->negotiated.rate);
}

Error Domain::finish_timed(Lease lease, Key key) noexcept
{
    if (!_impl)
        return Error::Closed;
    std::lock_guard guard(_impl->sync.lock);
    if (!key.generation || _impl->lease.token != lease || _impl->timed.key != key || _impl->timed.stopped ||
        _impl->lease.state != ReservationState::Held)
        return Error::Stale;
    if (_impl->lanes[lease._client._slot].current.status.terminal)
        return Error::Stale;
    _impl->timed.sealed = true;
    return Error::None;
}

Error Domain::pause_transport(Lease lease, Key key, TransportStop mode,
                              std::optional<Tick> transport_at) noexcept
{
    if (!_impl)
        return Error::Closed;
    std::lock_guard guard(_impl->sync.lock);
    if (!key.generation || _impl->lease.token != lease || _impl->timed.key != key || _impl->timed.stopped ||
        _impl->lease.state != ReservationState::Held)
        return Error::Stale;
    if (mode == TransportStop::Discard && _impl->lease.policy != ReservationPolicy::Exclusive)
        return Error::Busy;
    _impl->end_transport(_impl->lanes[lease._client._slot], Terminal::Stopped, mode);
    if (transport_at)
        _impl->saved_transport = transport_at;
    return Error::None;
}

Error Domain::release_output(Lease lease, TransportStop mode) noexcept
{
    if (!_impl)
        return Error::Closed;
    std::lock_guard guard(_impl->sync.lock);
    if (_impl->lease.token != lease || _impl->lease.state == ReservationState::Invalid ||
        _impl->lease.state == ReservationState::Releasing)
        return Error::Stale;
    if (mode == TransportStop::Discard &&
        (_impl->lease.policy != ReservationPolicy::Exclusive ||
         _impl->lease.state != ReservationState::Held))
        return Error::Busy;
    _impl->start_handoff(ReservationState::Releasing);
    _impl->end_transport(_impl->lanes[lease._client._slot], Terminal::Stopped, mode);
    return Error::None;
}

Error Domain::set_master_gain(Admin admin, Gain gain) noexcept
{
    if (initialization() != Error::None || !_impl->authorized(admin))
        return Error::Unauthorized;
    std::lock_guard guard(_impl->sync.lock);
    if (_impl->closing)
        return Error::Closed;
    if (gain.permille > Gain::unity)
        return Error::Invalid;
    _impl->route.master_gain = gain;
    return Error::None;
}

Shutdown Domain::shutdown() const noexcept
{
    if (initialization() != Error::None)
        return Shutdown::Complete;
    std::lock_guard guard(_impl->sync.lock);
    if (!_impl->closing)
        return Shutdown::Open;
    if (_impl->sink_quarantined ||
        std::any_of(_impl->jobs.begin(), _impl->jobs.end(), [](const Job &job) {
            return job.lane != max_clients && job.status.cleanup == Cleanup::Quarantined;
        }))
        return Shutdown::Quarantined;
    if (_impl->used.media.sessions || _impl->used.speech.sessions || _impl->sink_active)
        return Shutdown::Closing;
    return Shutdown::Complete;
}

Usage Domain::usage() const noexcept
{
    if (!_impl)
        return {};
    std::lock_guard guard(_impl->sync.lock);
    return _impl->used;
}

RouteStatus Domain::route_status() const noexcept
{
    if (!_impl)
        return {};
    std::lock_guard guard(_impl->sync.lock);
    return _impl->route;
}


void Domain::pump() noexcept
{
    if (initialization() != Error::None)
        return;
    for (size_t index = 0; index < _impl->jobs.size(); ++index)
        _impl->collect(index);
    _impl->open_if_needed();
    _impl->observe_presentation();
    for (size_t index = 0; index < _impl->lanes.size(); ++index)
        _impl->dispatch(index);
    _impl->render();
    _impl->settle_timing_stop();
    _impl->finish_drains();
    _impl->close_if_needed();
    _impl->complete_handoff();
}

Admission Domain::submit(Client client, std::optional<Key> old,
                         const Request &request) noexcept
{
    if (initialization() != Error::None)
        return {initialization(), {}};
    std::lock_guard guard(_impl->sync.lock);
    auto *lane = _impl->lookup(client);
    if (!lane || (old && old->client != client))
        return {Error::Unauthorized, {}};
    if (_impl->closing)
        return {Error::Closed, {}};
    if (_impl->discard_requested)
        return {Error::Busy, {}};
    if (!_impl->allows(client._slot) ||
        (_impl->lease.state != ReservationState::Invalid && _impl->lease.token._client == client))
        return {Error::Busy, {}};
    if (old && (old->generation == 0 || old->generation != lane->current.generation))
        return {Error::Stale, {}};
    if ((!old && lane->charged) ||
        (lane->job != no_job && _impl->jobs[lane->job].status.cleanup == Cleanup::Quarantined))
        return {Error::Busy, {}};
    if (_impl->route.error != Error::None)
        return {_impl->route.error, {}};
    if (lane->current.generation == UINT64_MAX)
        return {Error::Capacity, {}};

    Intent intent;
    if (const auto error = _impl->describe(request, lane->kind, intent); error != Error::None)
        return {error, {}};
    return _impl->enqueue(*lane, client, intent, Terminal::Replaced);
}

Admission Domain::seek(Key current, Client client, uint64_t frame) noexcept
{
    if (initialization() != Error::None)
        return {initialization(), {}};
    std::lock_guard guard(_impl->sync.lock);
    auto *lane = _impl->lookup(client);
    if (!lane || current.client != client)
        return {Error::Unauthorized, {}};
    if (_impl->closing)
        return {Error::Closed, {}};
    if (_impl->timed.key == current)
        return {Error::Busy, {}};
    if (!current.generation || current.generation != lane->current.generation ||
        lane->current.status.terminal)
        return {Error::Stale, {}};
    if (_impl->route.error != Error::None)
        return {_impl->route.error, {}};
    if (_impl->discard_requested || lane->pending() ||
        (lane->job != no_job && _impl->jobs[lane->job].retirement))
        return {Error::Busy, {}};
    if (lane->current.generation == UINT64_MAX)
        return {Error::Capacity, {}};
    const auto &status = lane->current.status;
    if (!status.native_format.rate)
        return {Error::Busy, {}};
    if (status.seek != SeekCapability::RandomAccess)
        return {Error::Unsupported, {}};
    if (status.length_frames && frame > *status.length_frames)
        return {Error::Invalid, {}};

    const auto *reopen = lane->job != no_job ? &_impl->jobs[lane->job].intent :
        (lane->draining && lane->request ? &*lane->request : nullptr);
    if (!reopen)
        return {Error::Busy, {}};
    auto intent = *reopen;
    intent.start_frame = frame;
    intent.gain = status.gain;
    return _impl->enqueue(*lane, client, intent, Terminal::Seeked);
}

Error Domain::control(Key key, Client client, Control command) noexcept
{
    if (initialization() != Error::None)
        return initialization();
    std::lock_guard guard(_impl->sync.lock);
    auto *lane = _impl->lookup(client);
    if (!lane || key.client != client)
        return Error::Unauthorized;
    if (key.generation != lane->current.generation || key.generation == 0)
        return Error::Stale;
    if (_impl->closing)
        return Error::Closed;
    if (_impl->timed.key == key)
        return Error::Busy;
    if (lane->current.status.terminal)
        return Error::Stale;

    if (command == Control::Stop)
    {
        _impl->cancel_pending(*lane, Terminal::Stopped);
        _impl->retire(*lane, Terminal::Stopped);
        _impl->adjust(*lane);
    }
    else
    {
        lane->paused = command == Control::Pause;
        if (lane->paused)
        {
            lane->current.status.state = State::Paused;
            _impl->request_tail_prime(lane->current.status.presentation);
        }
        else if (lane->pending())
            lane->current.status.state = State::Accepted;
        else if (lane->draining)
            lane->current.status.state = State::Running;
    }
    ++lane->revision;
    return Error::None;
}

Error Domain::set_gain(Key key, Client client, Gain gain) noexcept
{
    if (initialization() != Error::None)
        return initialization();
    std::lock_guard guard(_impl->sync.lock);
    auto *lane = _impl->lookup(client);
    if (!lane || key.client != client)
        return Error::Unauthorized;
    if (_impl->closing)
        return Error::Closed;
    if (!key.generation || key.generation != lane->current.generation ||
        lane->current.status.terminal)
        return Error::Stale;
    if (gain.permille > Gain::unity)
        return Error::Invalid;
    if (lane->request)
        lane->request->gain = gain;
    else
    {
        if (lane->job == no_job || _impl->jobs[lane->job].retirement)
            return Error::Stale;
        _impl->jobs[lane->job].status.gain = gain;
    }
    lane->current.status.gain = gain;
    ++lane->revision;
    return Error::None;
}

Query Domain::status(Key key, Client client) const noexcept
{
    if (initialization() != Error::None)
        return {};
    std::lock_guard guard(_impl->sync.lock);
    const auto *lane = _impl->lookup(client);
    if (!lane || key.client != client || key.generation == 0 ||
        key.generation > lane->current.generation)
        return {};
    if (key.generation == lane->current.generation)
        return {Observation::Known, lane->current.status};
    for (const auto &record : lane->history)
        if (record.generation == key.generation)
            return {Observation::Known, record.status};
    if (lane->job != no_job)
    {
        const auto &job = _impl->jobs[lane->job];
        if (job.intent.generation == key.generation && !job.status.terminal)
            return {Observation::Known, job.status};
    }
    return {Observation::Evicted, {}};
}

uint64_t Domain::revision(Client client) const noexcept
{
    if (initialization() != Error::None)
        return 0;
    std::lock_guard guard(_impl->sync.lock);
    const auto *lane = _impl->lookup(client);
    return lane ? lane->revision : 0;
}

Service::Service(Domain &domain) noexcept
    : _access_error(_access.initialize()), _domain(&domain)
{
}

void Service::close() noexcept
{
    if (_access_error != Error::None)
        return;
    std::lock_guard guard(_access);
    _domain = nullptr;
}

Admission Service::play(Client client, const Request &request) noexcept
{
    if (_access_error != Error::None)
        return Admission{_access_error, {}};
    std::lock_guard guard(_access);
    return _domain ? _domain->submit(client, {}, request) : Admission{Error::Closed, {}};
}

Admission Service::replace(Key current, Client client, const Request &request) noexcept
{
    if (_access_error != Error::None)
        return Admission{_access_error, {}};
    std::lock_guard guard(_access);
    return _domain ? _domain->submit(client, current, request) : Admission{Error::Closed, {}};
}

Admission Service::seek(Key current, Client client, uint64_t frame) noexcept
{
    if (_access_error != Error::None)
        return Admission{_access_error, {}};
    std::lock_guard guard(_access);
    return _domain ? _domain->seek(current, client, frame) : Admission{Error::Closed, {}};
}

Error Service::stop(Key key, Client client) noexcept
{
    if (_access_error != Error::None)
        return _access_error;
    std::lock_guard guard(_access);
    return _domain ? _domain->control(key, client, Domain::Control::Stop) : Error::Closed;
}

Error Service::set_gain(Key key, Client client, Gain gain) noexcept
{
    if (_access_error != Error::None)
        return _access_error;
    std::lock_guard guard(_access);
    return _domain ? _domain->set_gain(key, client, gain) : Error::Closed;
}

Error Service::pause(Key key, Client client) noexcept
{
    if (_access_error != Error::None)
        return _access_error;
    std::lock_guard guard(_access);
    return _domain ? _domain->control(key, client, Domain::Control::Pause) : Error::Closed;
}

Error Service::resume(Key key, Client client) noexcept
{
    if (_access_error != Error::None)
        return _access_error;
    std::lock_guard guard(_access);
    return _domain ? _domain->control(key, client, Domain::Control::Resume) : Error::Closed;
}

Query Service::status(Key key, Client client) const noexcept
{
    if (_access_error != Error::None)
        return Query{};
    std::lock_guard guard(_access);
    return _domain ? _domain->status(key, client) : Query{};
}

std::optional<PresentationFence> Service::fence(Key key, Client client) const noexcept
{
    const auto query = status(key, client);
    const auto &position = query.status.presentation;
    if (query.observation != Observation::Known || !position.submitted_end)
        return {};
    return PresentationFence{key, position.epoch, position.submitted_end};
}

namespace
{
FenceResult resolve_fence(const Query &query, const PresentationFence &fence,
                          FenceRequirement requirement) noexcept
{
    const auto &position = query.status.presentation;
    if (query.observation != Observation::Known || !fence.frame_end ||
        fence.epoch != position.epoch || fence.frame_end > position.submitted_end ||
        position.quality == PresentationQuality::Unknown)
        return FenceResult::Unavailable;
    if (fence.frame_end > position.presented_end &&
        (position.tail == FenceResult::Invalidated || position.tail == FenceResult::OutputError))
        return position.tail;
    if (requirement == FenceRequirement::Exact && position.quality != PresentationQuality::Exact)
        return FenceResult::Unavailable;
    return fence.frame_end <= position.presented_end ? FenceResult::Presented : FenceResult::Pending;
}
} // namespace

FenceResult Service::poll(PresentationFence fence, Client client,
                          FenceRequirement requirement) const noexcept
{
    return resolve_fence(status(fence.key, client), fence, requirement);
}

FenceResult Service::wait(PresentationFence fence, Client client, FenceRequirement requirement,
                           const Operation &operation) const noexcept
{
    while (!operation.cancelled())
    {
        const auto query = status(fence.key, client);
        const auto result = resolve_fence(query, fence, requirement);
        const bool expired = operation.expired();
        if (operation.cancelled())
            return FenceResult::Cancelled;
        if (result == FenceResult::Presented &&
            presentation_bound(query.status.presentation) <= operation.deadline)
            return FenceResult::Presented;
        if (expired)
            return FenceResult::TimedOut;
        if (result != FenceResult::Pending && result != FenceResult::Presented)
            return result;
        // The caller must leave the route coordinator free to publish progress.
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return FenceResult::Cancelled;
}

uint64_t Service::revision(Client client) const noexcept
{
    if (_access_error != Error::None)
        return 0;
    std::lock_guard guard(_access);
    return _domain ? _domain->revision(client) : 0;
}
} // namespace audio
