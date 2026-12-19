#include "AtariAudioDemo.h"

#include <algorithm>
#include <array>
#include <climits>
#include <cstdio>
#include <memory>
#include <new>

#include "AudioBufferedSource.h"
#include "AudioByteReader.h"
#include "AudioMp3Decoder.h"
#include "AudioToneProducer.h"
#include "AudioWavDecoder.h"
#include "ClassicDacSink.h"
#include "ESP32UARTChannel.h"
#include "driver/uart.h"
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "fnFS.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "pinmap.h"

#if !defined(BUILD_ATARI) || !defined(FN_CLASSIC_ATARI_AUDIO_GPIO) || defined(ENABLE_CONSOLE)
#error The audio demo requires a Classic Atari audio pinmap and exclusive debug UART input
#endif

namespace audio
{
namespace
{
constexpr uint32_t ordinary_rate = 44100;
constexpr auto timed_rate = ClassicDacSink::timed_sd_format.rate;
constexpr size_t read_ahead = 4096;
constexpr Tick timeout = ticks_per_second;
constexpr Tick media_reserve = 100000;
constexpr Tick timed_reserve = 500000;
constexpr Tick speech_reserve = 30000;
constexpr Tick pump_interval = 2000;
constexpr uint16_t block_frames = 480;
constexpr size_t internal_reserve = 32768;
constexpr auto internal_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
constexpr auto psram_caps = MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT;
constexpr auto dma_caps = MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA;

class SdSource final : public ByteSource
{
public:
    explicit SdSource(FileSystem &sd) noexcept : _sd(sd) {}

    Error open(std::string_view locator, const Operation &operation) noexcept override
    {
        if (operation.cancelled() || operation.expired())
            return operation.cancelled() ? Error::Closed : Error::Timeout;
        if (!_sd.running() || !locator.starts_with("sd:/audio/") ||
            locator.find('\0') != locator.npos)
            return Error::Open;
        // Use the mounted VFS path with bounded storage on the worker.
        char path[max_request_bytes + 24];
        const auto relative = locator.substr(3);
        const auto size = std::snprintf(path, sizeof(path), "%s%.*s", _sd.basepath(),
                                        static_cast<int>(relative.size()), relative.data());
        if (size < 0 || static_cast<size_t>(size) >= sizeof(path))
            return Error::Invalid;
        _file.reset(std::fopen(path, "rb"));
        if (!_file)
            return Error::Open;
        if (std::fseek(_file.get(), 0, SEEK_END) != 0)
            return Error::Source;
        const auto length = std::ftell(_file.get());
        if (length < 0 || std::fseek(_file.get(), 0, SEEK_SET) != 0)
            return Error::Source;
        _length = length;
        if (operation.cancelled())
            return Error::Closed;
        return operation.expired() ? Error::Timeout : Error::None;
    }

    SourceInfo info() const noexcept override
    {
        return {SeekCapability::RandomAccess, _length};
    }

    Transfer read(std::span<uint8_t> bytes, const Operation &operation) noexcept override
    {
        const auto check = detail::operation_status(operation);
        if (check.flow != Flow::Data)
            return check;
        const auto count = std::fread(bytes.data(), 1, bytes.size(), _file.get());
        _position += count;
        if (count)
            return {Flow::Data, count};
        if (std::ferror(_file.get()) || !std::feof(_file.get()))
            return {Flow::Failure, 0, Error::Source};
        if (_position < _length)
            return {Flow::Failure, 0, Error::Truncated};
        return {Flow::End, 0, Error::None, EndEvidence::LengthSatisfied};
    }

    SeekResult seek_bytes(uint64_t offset, const Operation &operation) noexcept override
    {
        if (operation.cancelled() || operation.expired())
            return {operation.cancelled() ? Error::Closed : Error::Timeout,
                    SeekCursor::Unchanged};
        if (offset > _length || offset > LONG_MAX)
            return {Error::Invalid, SeekCursor::Unchanged};
        if (std::fseek(_file.get(), static_cast<long>(offset), SEEK_SET) != 0)
            return {Error::Source, SeekCursor::Lost};
        _position = offset;
        return {Error::None, SeekCursor::Positioned};
    }

private:
    struct CloseFile
    {
        void operator()(std::FILE *file) const noexcept
        {
            if (std::fclose(file) != 0)
                std::printf("audio SD close failed\n");
        }
    };

    FileSystem &_sd;
    std::unique_ptr<std::FILE, CloseFile> _file;
    uint64_t _length = 0;
    uint64_t _position = 0;
};

class DemoSource final : public ByteSource
{
public:
    static std::unique_ptr<ByteSource> make(const void *context) noexcept
    {
        auto *sd = *static_cast<FileSystem *const *>(context);
        auto storage = std::unique_ptr<uint8_t, Release>(
            static_cast<uint8_t *>(heap_caps_malloc(read_ahead, psram_caps)));
        if (!storage)
            return {};
        return std::unique_ptr<ByteSource>(new (std::nothrow)
                                               DemoSource(*sd, std::move(storage)));
    }

    Error open(std::string_view locator, const Operation &operation) noexcept override
    {
        return _buffer.open(locator, operation);
    }
    SourceInfo info() const noexcept override { return _buffer.info(); }
    Transfer read(std::span<uint8_t> bytes, const Operation &operation) noexcept override
    {
        return _buffer.read(bytes, operation);
    }
    SeekResult seek_bytes(uint64_t offset, const Operation &operation) noexcept override
    {
        return _buffer.seek_bytes(offset, operation);
    }

private:
    struct Release
    {
        void operator()(uint8_t *storage) const noexcept { heap_caps_free(storage); }
    };

    DemoSource(FileSystem &sd, std::unique_ptr<uint8_t, Release> storage) noexcept
        : _storage(std::move(storage)), _source(sd),
          _buffer(_source, {_storage.get(), read_ahead})
    {
    }

    std::unique_ptr<uint8_t, Release> _storage;
    SdSource _source;
    BufferedSource _buffer;
};

class Demo
{
public:
    explicit Demo(FileSystem &sd) noexcept : _sd(&sd) {}

    void run() noexcept
    {
        esp_timer_create_args_t args{};
        args.callback = [](void *task) { xTaskNotifyGive(static_cast<TaskHandle_t>(task)); };
        args.arg = xTaskGetCurrentTaskHandle();
        args.name = "audio-demo";
        args.skip_unhandled_events = true;
        esp_timer_handle_t timer = nullptr;
        if (esp_timer_create(&args, &timer) != ESP_OK)
            return;
        if (esp_timer_start_periodic(timer, pump_interval) != ESP_OK)
        {
            if (esp_timer_delete(timer) != ESP_OK)
                std::printf("audio timer release failed\n");
            return;
        }
        std::printf("audio ready. Send audio help\n");
        for (;;)
        {
            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            if (_domain)
            {
                pump();
                update();
            }
            read_command();
        }
    }

private:
    enum class Stage
    {
        Idle,
        Ordinary,
        Acquire,
        Prefill,
        Timed,
        Paused,
        Release,
        Closing
    };

    static uint32_t fifo_bytes(uint32_t rate, Tick reserve) noexcept
    {
        return 2 * ((rate * reserve + ticks_per_second - 1) / ticks_per_second + block_frames);
    }

    Error setup(uint32_t rate, Tick reserve) noexcept
    {
        const std::array profile{
            WorkerProfile{_codecs[1].worker_stack_bytes, WorkerUse::Media},
            WorkerProfile{8192, WorkerUse::Speech}};
        auto runtime = make_native_runtime(profile);
        auto clock = make_native_clock();
        auto sink = make_classic_dac_sink(FN_CLASSIC_ATARI_AUDIO_GPIO);
        if (!runtime || !clock || !sink)
            return Error::Allocation;
        const auto control = Domain::control_memory(*runtime);
        const auto standing = control.internal + runtime->standing_internal_bytes();
        const auto media = fifo_bytes(rate, reserve) + read_ahead + _codecs[1].cost.psram;
        const auto speech = fifo_bytes(rate, speech_reserve);
        if (heap_caps_get_free_size(internal_caps) < standing + internal_reserve ||
            heap_caps_get_largest_free_block(internal_caps) <
                std::max(control.internal, profile.front().stack_bytes) ||
            heap_caps_get_free_size(psram_caps) < control.psram + media + speech)
            return Error::Capacity;
        const Config config{.media = {1, {1, 1, static_cast<uint32_t>(media), 8192, 0, 16}},
                            .speech = {1, {1, 0, speech, 2048, 0, 6}},
                            .startup_timeout = timeout,
                            .read_timeout = timeout,
                            .retire_timeout = timeout,
                            .sink_timeout = timeout,
                            .output = {rate, 1},
                            .block_frames = block_frames,
                            .standing_internal_budget = standing,
                            .prebuffer = reserve,
                            .speech_prebuffer = speech_reserve,
                            .standing_psram_budget = control.psram};
        auto domain = std::unique_ptr<Domain>(new (std::nothrow) Domain(
            ++_instance, config, {std::span(&_source, 1), _codecs, std::span(&_tone, 1)},
            std::move(runtime), std::move(clock), std::move(sink)));
        if (!domain)
            return Error::Allocation;
        if (const auto error = domain->initialization(); error != Error::None)
            return error;
        _admin = domain->authority();
        const auto media_client = domain->register_client(_admin, LaneClass::Media);
        const auto speech_client = domain->register_client(_admin, LaneClass::Speech);
        if (media_client.error != Error::None || speech_client.error != Error::None)
            return Error::Capacity;
        _media = media_client.client;
        _speech = speech_client.client;
        _domain = std::move(domain);
        _service.emplace(*_domain);
        _media_key = _speech_key = _paused_key = {};
        _native_start = _transport = _min_dma = 0;
        _quarantined = false;
        return Error::None;
    }

    void begin(std::string_view name, std::optional<size_t> codec, Stage stage) noexcept
    {
        if (_domain)
            return report(Error::Busy);
        if (codec && (name.empty() || name == "." || name == ".." ||
                      name.find('\0') != name.npos || name.find_first_of("/\\") != name.npos ||
                      name.size() >= _locator.size() - prefix.size()))
            return report(Error::Invalid);
        if (codec)
        {
            std::ranges::copy(prefix, _locator.begin());
            std::ranges::copy(name, _locator.begin() + prefix.size());
            _locator[prefix.size() + name.size()] = '\0';
        }
        _request = {.locator = codec ? std::string_view(_locator.data()) : std::string_view{},
                    .codec = codec,
                    .channels = codec && stage == Stage::Ordinary ? ChannelMap::Mono
                                                                  : ChannelMap::Preserve};
        const auto rate = stage == Stage::Acquire ? timed_rate : ordinary_rate;
        const auto reserve = stage == Stage::Acquire ? timed_reserve : media_reserve;
        if (const auto error = setup(rate, reserve); error != Error::None)
            return report(error);
        _stage = stage;
        _deadline = esp_timer_get_time() + 5 * timeout;
        if (stage == Stage::Acquire)
        {
            const auto reservation =
                _domain->reserve_output(_admin, _media, ReservationPolicy::Exclusive);
            if (reservation.error != Error::None)
                return finish(reservation.error);
            _lease = reservation.lease;
        }
        else
        {
            const auto result = _service->play(_media, _request);
            if (result.error != Error::None)
                return finish(result.error);
            _media_key = result.key;
        }
        _min_dma = heap_caps_get_free_size(dma_caps);
        report(Error::None);
    }

    void pump() noexcept
    {
        if (_stage != Stage::Timed)
        {
            _domain->pump();
            _domain->pump();
            return;
        }
        auto accepted = _domain->route_status().accepted_frames;
        _domain->pump();
        _domain->pump();
        // Retry stale offers promptly and use available descriptor space after a late wake.
        for (size_t pass = 0; pass < 6; ++pass)
        {
            const auto progress = _domain->route_status().accepted_frames;
            if (progress == accepted)
                return;
            accepted = progress;
            _domain->pump();
        }
    }

    void update() noexcept
    {
        _min_dma = std::min(_min_dma, heap_caps_get_free_size(dma_caps));
        if ((_stage == Stage::Acquire || _stage == Stage::Prefill || _stage == Stage::Timed ||
             _stage == Stage::Release) &&
            static_cast<Tick>(esp_timer_get_time()) >= _deadline)
            return finish(Error::Timeout);
        switch (_stage)
        {
        case Stage::Acquire:
            prepare();
            return;
        case Stage::Prefill:
            schedule();
            return;
        case Stage::Ordinary:
            check_ordinary();
            return;
        case Stage::Timed:
            check_timed();
            return;
        case Stage::Release:
            check_release();
            return;
        case Stage::Closing:
            reap();
            return;
        case Stage::Idle:
        case Stage::Paused:
            return;
        }
    }

    void prepare() noexcept
    {
        const auto position = _domain->transport_status(_lease);
        if (position.handoff_error != Error::None)
            return finish(position.handoff_error);
        if (position.reservation != ReservationState::Held)
            return;
        if (_paused_key.generation)
        {
            if (position.route_epoch)
                return;
            const auto paused = _service->status(_paused_key, _media).status;
            if (paused.error != Error::None || paused.skipped_frames ||
                paused.presentation.tail != FenceResult::Presented)
                return finish(Error::Output);
            _paused_key = {};
        }
        const auto result = _domain->prepare_timed(_lease, _request, _native_start);
        if (result.error == Error::Busy)
            return;
        if (result.error != Error::None)
            return finish(result.error);
        _media_key = result.key;
        _stage = Stage::Prefill;
        _deadline = esp_timer_get_time() + 5 * timeout;
    }

    void schedule() noexcept
    {
        const auto status = _service->status(_media_key, _media).status;
        if (status.terminal)
            return finish(status.error == Error::None ? Error::Output : status.error);
        const auto position = _domain->transport_status(_lease);
        if (!status.native_format.rate ||
            position.clock.quality != PresentationQuality::Estimated)
            return;
        if (status.native_format != Format{timed_rate, 1} ||
            position.output != status.native_format || !status.length_frames ||
            *status.length_frames <= _native_start)
            return finish(Error::Unsupported);
        const auto needed = std::min<uint64_t>(*status.length_frames - _native_start,
                                               timed_rate * timed_reserve / ticks_per_second);
        if (status.queued_frames < needed)
            return;
        _anchor = esp_timer_get_time() + 105013;
        const auto error = _domain->publish(
            _lease, _media_key,
            {_native_start, *status.length_frames, _transport, _anchor, position.route_epoch});
        if (error != Error::None)
            return finish(error);
        if (const auto sealed = _domain->finish_timed(_lease, _media_key);
            sealed != Error::None)
            return finish(sealed);
        _expected_frames = *status.length_frames - _native_start;
        _stage = Stage::Timed;
        _deadline = _anchor + _expected_frames * ticks_per_second / timed_rate + 2 * timeout;
        std::printf("audio scheduled epoch=%llu native=%llu prefill=%u\n",
                    count(position.route_epoch), count(_native_start),
                    static_cast<unsigned>(status.queued_frames));
    }

    void pause() noexcept
    {
        if (_stage != Stage::Timed)
            return report(Error::Busy);
        const auto position = _domain->transport_status(_lease);
        const auto now = static_cast<Tick>(esp_timer_get_time());
        if (now <= _anchor || !position.transport_time || !position.next_native_frame)
            return report(Error::Busy);
        const auto delta = *position.transport_time - _transport;
        const auto frame = _native_start + delta * timed_rate / ticks_per_second;
        if (!delta || frame >= _native_start + _expected_frames)
            return report(Error::Busy);
        if (const auto error = _domain->pause_transport(
                _lease, _media_key, TransportStop::Drain, position.transport_time);
            error != Error::None)
            return report(error);
        _paused_key = _media_key;
        _transport = *position.transport_time;
        _native_start = frame;
        _stage = Stage::Paused;
        std::printf("audio paused native=%llu\n", count(frame));
    }

    void check_ordinary() noexcept
    {
        const auto primary = _service->status(_media_key, _media).status;
        if (!primary.terminal)
            return;
        if (_speech_key.generation && !_service->status(_speech_key, _speech).status.terminal)
            return;
        print_status(primary);
        finish(primary.error);
    }

    void check_timed() noexcept
    {
        const auto status = _service->status(_media_key, _media).status;
        if (!status.terminal)
            return;
        print_status(status);
        const auto receipt = _domain->timed_span_result(_lease, _media_key, _transport);
        if (!receipt || receipt->skipped_frames || receipt->cancelled_frames ||
            receipt->submitted_frames != _expected_frames || !receipt->fence ||
            !receipt->first_slot || !receipt->last_slot ||
            *receipt->last_slot - *receipt->first_slot + 1 != _expected_frames ||
            _service->poll(*receipt->fence, _media, FenceRequirement::AllowEstimate) !=
                FenceResult::Presented)
            return finish(status.error == Error::None ? Error::Output : status.error);
        std::printf("audio slots first=%llu last=%llu\n", count(*receipt->first_slot),
                    count(*receipt->last_slot));
        if (const auto error = _domain->release_output(_lease); error != Error::None)
            return finish(error);
        _stage = Stage::Release;
        _deadline = esp_timer_get_time() + 2 * timeout;
    }

    void check_release() noexcept
    {
        const auto position = _domain->transport_status(_lease);
        if (position.handoff_error != Error::None)
            return finish(position.handoff_error);
        if (position.reservation == ReservationState::Invalid)
            finish(Error::None);
    }

    void finish(Error error) noexcept
    {
        _result = error;
        _service->close();
        const auto stopped = _domain->request_shutdown(_admin);
        if (stopped != Error::None)
            _result = stopped;
        _stage = Stage::Closing;
    }

    void reap() noexcept
    {
        const auto state = _domain->shutdown();
        if (state == Shutdown::Quarantined && !_quarantined)
        {
            _quarantined = true;
            std::printf("audio cleanup quarantined\n");
        }
        if (state != Shutdown::Complete)
            return;
        const auto route = _domain->route_status();
        _service.reset();
        _domain.reset();
        _stage = Stage::Idle;
        std::printf(
            "audio done error=%u route_error=%u dma_min=%u internal=%u dma=%u psram=%u\n",
            unsigned(_result), unsigned(route.error), static_cast<unsigned>(_min_dma),
            static_cast<unsigned>(heap_caps_get_free_size(internal_caps)),
            static_cast<unsigned>(heap_caps_get_free_size(dma_caps)),
            static_cast<unsigned>(heap_caps_get_free_size(psram_caps)));
    }

    void read_command() noexcept
    {
        for (size_t index = 0; index < 32; ++index)
        {
            uint8_t byte;
            if (uart_read_bytes(FN_UART_DEBUG, &byte, 1, 0) != 1)
                return;
            if (byte == '\r' || byte == '\n')
            {
                if (_command_size && _command_size < _command.size())
                    command({_command.data(), _command_size});
                _command_size = 0;
            }
            else if (_command_size < _command.size())
                _command[_command_size++] = static_cast<char>(byte);
        }
    }

    void command(std::string_view line) noexcept
    {
        if (!line.starts_with("audio "))
            return;
        line.remove_prefix(6);
        if (line == "tone")
            return begin({}, {}, Stage::Ordinary);
        if (line.starts_with("wav "))
            return begin(line.substr(4), 0, Stage::Ordinary);
        if (line.starts_with("mp3 "))
            return begin(line.substr(4), 1, Stage::Ordinary);
        if (line.starts_with("timed "))
            return begin(line.substr(6), 0, Stage::Acquire);
        if (line == "help")
        {
            std::printf("audio tone | wav FILE | mp3 FILE | timed FILE | speech | pause | "
                        "resume | status | stop\n");
            return;
        }
        if (!_domain || _stage == Stage::Closing)
            return report(Error::Closed);
        if (line == "pause")
            return pause();
        if (line == "resume" && _stage == Stage::Paused)
        {
            _stage = Stage::Acquire;
            _deadline = esp_timer_get_time() + 5 * timeout;
            return report(Error::None);
        }
        if (line == "stop")
            return finish(Error::None);
        if (line == "status")
            return print_status(_service->status(_media_key, _media).status);
        if (line == "speech")
        {
            const auto result = _service->play(_speech, {});
            if (result.error == Error::None)
                _speech_key = result.key;
            return report(result.error);
        }
        report(Error::Invalid);
    }

    static unsigned long long count(uint64_t value) noexcept
    {
        return static_cast<unsigned long long>(value);
    }

    static void report(Error error) noexcept
    {
        std::printf("audio command error=%u\n", unsigned(error));
    }

    static void print_status(const Status &status) noexcept
    {
        std::printf(
            "audio status state=%u error=%u submitted=%llu presented=%llu skipped=%llu\n",
            unsigned(status.state), unsigned(status.error), count(status.submitted_frames),
            count(status.presentation.presented_frames), count(status.skipped_frames));
    }

    static constexpr std::string_view prefix = "sd:/audio/";
    FileSystem *_sd;
    const SourceAdapter _source{"sd", {0, 0, read_ahead}, DemoSource::make, &_sd};
    const std::array<CodecAdapter, 2> _codecs{wav_codec(), mp3_codec()};
    const Tone _beep{{ordinary_rate, 1}, 880, 4096, ordinary_rate / 3};
    const ProducerAdapter _tone = tone_producer(_beep);
    std::unique_ptr<Domain> _domain;
    std::optional<Service> _service;
    Admin _admin;
    Client _media;
    Client _speech;
    Key _media_key;
    Key _speech_key;
    Key _paused_key;
    Lease _lease;
    uint64_t _instance = 0;
    Tick _anchor = 0;
    Tick _deadline = 0;
    Tick _transport = 0;
    uint64_t _native_start = 0;
    uint64_t _expected_frames = 0;
    size_t _min_dma = 0;
    Error _result = Error::None;
    Stage _stage = Stage::Idle;
    bool _quarantined = false;
    std::array<char, max_request_bytes + 1> _locator{};
    Request _request;
    std::array<char, max_request_bytes + 1> _command{};
    size_t _command_size = 0;
};
} // namespace

void start_atari_audio_demo(FileSystem &sd) noexcept
{
    const auto created = xTaskCreatePinnedToCore(
        [](void *context) {
            {
                Demo demo(*static_cast<FileSystem *>(context));
                demo.run();
            }
            vTaskDelete(nullptr);
        },
        "audio-demo", 8192, &sd, 14, nullptr, 0);
    if (created != pdPASS)
        std::printf("audio task allocation failed\n");
}
} // namespace audio
