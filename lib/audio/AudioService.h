#ifndef FUJINET_AUDIO_SERVICE_H
#define FUJINET_AUDIO_SERVICE_H

#include "AudioMutex.h"
#include "AudioPcm.h"
#include "AudioRuntime.h"
#include "AudioSink.h"

namespace audio
{
class Domain;

class Admin
{
    friend class Domain;
    const Domain *_domain = nullptr;
    uint64_t _instance = 0;
};

class Client
{
    friend class Domain;
    const Domain *_domain = nullptr;
    uint64_t _instance = 0;
    uint64_t _registration = 0;
    size_t _slot = max_clients;

public:
    bool operator==(const Client &) const = default;
};

struct Key
{
    Client client;
    uint64_t generation = 0;
    bool operator==(const Key &) const = default;
};

enum class ReservationPolicy { Exclusive, AllowSpeech };
enum class ReservationState { Invalid, Pending, Held, Releasing };
enum class TransportStop { Drain, Discard };

class Lease
{
    friend class Domain;
    Client _client;
    uint64_t _generation = 0;
public:
    bool operator==(const Lease &) const = default;
};

struct Reservation
{
    Error error = Error::None;
    Lease lease;
};

// Times use microseconds. Native ranges are half-open. At an adjacent boundary,
// use the segment's transport start plus the floored rational native-frame offset.
// A new Key starts a transport generation and can anchor at another source position.
struct TimedSpan
{
    uint64_t native_begin = 0;
    uint64_t native_end = 0;
    Tick transport_begin = 0;
    Tick presentation_at = 0;
    uint64_t route_epoch = 0;
};

struct TransportStatus
{
    ReservationState reservation = ReservationState::Invalid;
    uint64_t route_epoch = 0;
    Format output;
    OutputClock clock;
    std::optional<Tick> transport_time;
    Key key;
    uint64_t converted_consumed = 0;
    std::optional<uint64_t> next_native_frame;
    Error handoff_error = Error::None;
    uint64_t registration = 0;
    uint64_t lease_generation = 0;
};

using MakeSource = std::unique_ptr<ByteSource> (*)(const void *context) noexcept;
using MakeDecoder = std::unique_ptr<Decoder> (*)(const void *context) noexcept;
using MakeProducer = std::unique_ptr<PcmProducer> (*)(const void *context) noexcept;
using MatchCodec = bool (*)(std::span<const uint8_t> prefix) noexcept;

struct SourceAdapter
{
    std::string_view scheme;
    Resources cost;
    MakeSource create;
    const void *context = nullptr;
};

struct CodecAdapter
{
    Resources cost;
    MakeDecoder create;
    const void *context = nullptr;
    MatchCodec matches = nullptr;
    std::string_view extension;
    std::span<const std::string_view> mime_types;
    SeekCapability required_seek = SeekCapability::Sequential;
    size_t worker_stack_bytes = 0;
};

struct ProducerAdapter
{
    Resources cost;
    MakeProducer create;
    const void *context = nullptr;
};

struct Adapters
{
    std::span<const SourceAdapter> sources;
    std::span<const CodecAdapter> codecs;
    std::span<const ProducerAdapter> producers;
};

struct CodecHints
{
    std::string_view mime_type;
};

struct Request
{
    std::string_view locator;
    size_t adapter = 0;
    std::optional<size_t> codec;
    StreamUse use = StreamUse::Finite;
    // Without an explicit codec, providing hints selects automatic detection.
    std::optional<CodecHints> hints;
    ChannelMap channels = ChannelMap::Preserve;
    Gain gain;
};

struct Admission
{
    Error error = Error::None;
    Key key;
};

struct Registration
{
    Error error = Error::None;
    Client client;
};

enum class Observation
{
    Known,
    Evicted,
    Invalid
};
struct Query
{
    Observation observation = Observation::Invalid;
    Status status;
};

struct PresentationFence
{
    Key key;
    uint64_t epoch = 0;
    uint64_t frame_end = 0;
};

struct TimedSpanResult
{
    uint64_t submitted_frames = 0;
    uint64_t skipped_frames = 0;
    std::optional<PresentationFence> fence;
    uint64_t cancelled_frames = 0;
    std::optional<uint64_t> first_slot;
    std::optional<uint64_t> last_slot;
};

struct Usage
{
    Capacity media;
    Capacity speech;
    size_t standing_internal_bytes = 0;
};

struct RouteStatus
{
    uint64_t epoch = 0;
    uint64_t accepted_frames = 0;
    Error error = Error::None;
    Gain master_gain;
    uint32_t discarded_tails = 0;
    SinkPresentation presentation;
    FenceResult unresolved = FenceResult::Unavailable;
};


class Service
{
public:
    explicit Service(Domain &domain) noexcept;
    Admission play(Client client, const Request &request) noexcept;
    Admission replace(Key current, Client client, const Request &request) noexcept;
    // Seek retires the current key and returns a successor at a native frame offset.
    Admission seek(Key current, Client client, uint64_t frame) noexcept;
    Error stop(Key key, Client client) noexcept;
    Error pause(Key key, Client client) noexcept;
    Error resume(Key key, Client client) noexcept;
    Error set_gain(Key key, Client client, Gain gain) noexcept;
    Query status(Key key, Client client) const noexcept;
    std::optional<PresentationFence> fence(Key key, Client client) const noexcept;
    FenceResult poll(PresentationFence fence, Client client, FenceRequirement requirement) const noexcept;
    FenceResult wait(PresentationFence fence, Client client, FenceRequirement requirement,
                     const Operation &operation) const noexcept;
    uint64_t revision(Client client) const noexcept;
    // Wait for calls already using the domain and detach future calls.
    void close() noexcept;

private:
    mutable detail::Mutex _access;
    const Error _access_error;
    Domain *_domain;
};

// Assembly supplies a fresh nonzero instance on reuse. Adapters are immutable and
// outlive the domain. Only the assembly's coordinator calls pump().
class Domain
{
public:
    Domain(uint64_t instance, const Config &config, Adapters adapters,
           std::unique_ptr<Runtime> runtime, std::unique_ptr<Clock> clock,
           std::unique_ptr<Sink> sink) noexcept;
    ~Domain();

    Domain(const Domain &) = delete;
    Domain &operator=(const Domain &) = delete;

    static size_t control_bytes() noexcept;
    struct ControlMemory
    {
        size_t internal;
        size_t psram;
    };
    static ControlMemory control_memory(const Runtime &runtime) noexcept;
    Error initialization() const noexcept;
    Admin authority() const noexcept;
    Registration register_client(Admin admin, LaneClass kind) noexcept;
    Error revoke(Admin admin, Client client) noexcept;
    Error request_shutdown(Admin admin) noexcept;
    Error discard_output(Admin admin) noexcept;
    Reservation reserve_output(Admin admin, Client client, ReservationPolicy policy) noexcept;
    TransportStatus transport_status(Lease lease) const noexcept;
    std::optional<TimedSpanResult> timed_span_result(Lease lease, Key key,
                                                    Tick transport_begin) const noexcept;
    Admission prepare_timed(Lease lease, const Request &request, uint64_t native_start = 0) noexcept;
    Error publish(Lease lease, Key key, const TimedSpan &span) noexcept;
    Error finish_timed(Lease lease, Key key) noexcept;
    Error pause_transport(Lease lease, Key key, TransportStop mode,
                          std::optional<Tick> transport_at = {}) noexcept;
    Error release_output(Lease lease, TransportStop mode = TransportStop::Drain) noexcept;
    Error set_master_gain(Admin admin, Gain gain) noexcept;
    Shutdown shutdown() const noexcept;
    Usage usage() const noexcept;
    RouteStatus route_status() const noexcept;
    void pump() noexcept;

private:
    friend class Service;
    class Impl;
    struct Release
    {
        Runtime *runtime = nullptr;
        void operator()(Impl *impl) const noexcept;
    };
    std::unique_ptr<Runtime> _runtime;
    std::unique_ptr<Impl, Release> _impl;
    Error _initialization = Error::Invalid;

    Admission submit(Client client, std::optional<Key> old, const Request &request) noexcept;
    Admission seek(Key current, Client client, uint64_t frame) noexcept;
    enum class Control
    {
        Stop,
        Pause,
        Resume
    };
    Error control(Key key, Client client, Control command) noexcept;
    Error set_gain(Key key, Client client, Gain gain) noexcept;
    Query status(Key key, Client client) const noexcept;
    uint64_t revision(Client client) const noexcept;
};
} // namespace audio
#endif
