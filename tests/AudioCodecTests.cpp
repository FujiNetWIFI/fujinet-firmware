#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <barrier>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <new>
#include <thread>
#include <vector>

#include "AudioCodecSelector.h"
#include "AudioBufferedSource.h"
#include "AudioManualRuntime.h"
#include "AudioMp3Decoder.h"
#include "AudioPcmMemoryProducer.h"
#include "AudioToneProducer.h"
#include "AudioWavDecoder.h"
#include "global_types.h"

namespace
{
using namespace audio;
using audio::test::ManualRuntime;
using Bytes = std::vector<uint8_t>;

class TestClock final : public Clock
{
public:
    Tick now() const noexcept override { return time; }
    Tick time = 0;
};

class MemorySource final : public ByteSource
{
public:
    explicit MemorySource(std::span<const uint8_t> bytes) : _bytes(bytes) {}

    Error open(std::string_view, const Operation &) noexcept override { return Error::None; }
    SourceInfo info() const noexcept override { return {seek, length}; }

    SeekResult seek_bytes(uint64_t offset, const Operation &) noexcept override
    {
        if (seek != SeekCapability::RandomAccess)
            return {};
        if (seek_failure.error != Error::None)
            return seek_failure;
        if (offset > _bytes.size())
            return {Error::Invalid};
        position = static_cast<size_t>(offset);
        return {Error::None, SeekCursor::Positioned};
    }

    Transfer read(std::span<uint8_t> output, const Operation &) noexcept override
    {
        if (position >= fail_at)
            return {Flow::Failure, 0, Error::Source};
        if (position >= stall_at && !stalled)
        {
            stalled = true;
            return {Flow::WouldBlock};
        }
        if (position == _bytes.size())
            return {Flow::End, 0, Error::None, evidence};
        const auto count = std::min({output.size(), granularity, _bytes.size() - position,
                                     fail_at - position, !stalled && stall_at > position
                                         ? stall_at - position : SIZE_MAX});
        std::copy_n(_bytes.data() + position, count, output.begin());
        position += count;
        return {Flow::Data, count};
    }

    std::optional<uint64_t> length;
    SeekCapability seek = SeekCapability::Sequential;
    SeekResult seek_failure{Error::None};
    EndEvidence evidence = EndEvidence::CloseDelimited;
    size_t granularity = 7;
    size_t fail_at = SIZE_MAX;
    size_t stall_at = SIZE_MAX;
    size_t position = 0;
    bool stalled = false;

private:
    std::span<const uint8_t> _bytes;
};

struct DecoderTest
{
    TestClock clock;
    std::atomic<bool> cancelled{false};
    Operation operation{clock, cancelled, 50};
    MemorySource source;
    std::unique_ptr<Decoder> decoder;

    DecoderTest(const CodecAdapter &codec, const Bytes &data)
        : source(data), decoder(codec.create(codec.context))
    {
        REQUIRE(decoder);
        decoder->bind(source);
    }

    ProducerOpen open()
    {
        const auto first = decoder->open({}, operation);
        if (first.state == ProducerStart::WouldBlock)
            return decoder->open({}, operation);
        return first;
    }
};

TEST_CASE("bounded source buffering serves partial data before preserving stream evidence")
{
    const Bytes data{0, 1, 2, 3, 4, 5, 6};
    MemorySource raw(data);
    raw.stall_at = 5;
    std::array<uint8_t, 8> storage{};
    BufferedSource source(raw, storage);
    TestClock clock;
    std::atomic<bool> cancel{false};
    const Operation operation{clock, cancel, 50};
    std::array<uint8_t, 2> output{};
    REQUIRE(source.open({}, operation) == Error::None);
    CHECK(source.info().seek == SeekCapability::Sequential);
    CHECK(source.read(output, operation).count == 2);
    CHECK(raw.position == 5);
    CHECK(source.read(output, operation).count == 2);
    CHECK(output[0] == 2);
    CHECK(source.read(output, operation).count == 1);
    CHECK(output[0] == 4);
    CHECK(source.read(output, operation).flow == Flow::WouldBlock);
    SUBCASE("the upstream EOF evidence survives buffered delivery")
    {
        CHECK(source.read(output, operation).count == 2);
        CHECK(source.read(output, operation).evidence == EndEvidence::CloseDelimited);
        CHECK(source.read(output, operation).flow == Flow::End);
    }
    SUBCASE("a source failure remains sticky")
    {
        raw.fail_at = 6;
        CHECK(source.read(output, operation).count == 1);
        CHECK(source.read(output, operation).error == Error::Source);
        CHECK(source.read(output, operation).flow == Flow::Failure);
    }
}

TEST_CASE("buffered seek preserves cache only when the underlying cursor is unchanged")
{
    const Bytes data{0, 1, 2, 3, 4, 5, 6, 7};
    MemorySource raw(data);
    raw.seek = SeekCapability::RandomAccess;
    std::array<uint8_t, 4> storage{};
    BufferedSource source(raw, storage);
    TestClock clock;
    std::atomic<bool> cancel{false};
    const Operation operation{clock, cancel, 50};
    std::array<uint8_t, 1> output{};
    REQUIRE(source.open({}, operation) == Error::None);
    REQUIRE(source.read(output, operation).count == 1);
    raw.seek_failure = {Error::Source, SeekCursor::Unchanged};
    CHECK(source.seek_bytes(6, operation).cursor == SeekCursor::Unchanged);
    CHECK(source.read(output, operation).count == 1);
    CHECK(output[0] == 1);
    raw.seek_failure = {Error::Source, SeekCursor::Lost};
    CHECK(source.seek_bytes(6, operation).cursor == SeekCursor::Lost);
    CHECK(source.read(output, operation).flow == Flow::Failure);
    raw.seek_failure = {Error::None};
    REQUIRE(source.seek_bytes(6, operation).cursor == SeekCursor::Positioned);
    cancel = true;
    CHECK(source.read(output, operation).flow == Flow::Cancelled);
    cancel = false;
    clock.time = operation.deadline;
    CHECK(source.read(output, operation).error == Error::Timeout);
    clock.time = 0;
    CHECK(source.read(output, operation).count == 1);
    CHECK(output[0] == 6);
}

struct Decoded
{
    std::vector<int16_t> samples;
    Transfer terminal{Flow::Failure, 0, Error::Timeout};
    size_t stalls = 0;
};

Decoded drain(PcmProducer &producer, Format format, const Operation &operation)
{
    Decoded decoded;
    std::array<int16_t, 62> samples;
    for (size_t step = 0; step < 2000; ++step)
    {
        const auto result = producer.read({format, samples}, operation);
        if (result.flow == Flow::Data)
        {
            REQUIRE(result.count <= samples.size() / format.channels);
            decoded.samples.insert(decoded.samples.end(), samples.begin(),
                                   samples.begin() + result.count * format.channels);
        }
        else if (result.flow == Flow::WouldBlock)
            ++decoded.stalls;
        else
        {
            decoded.terminal = result;
            break;
        }
    }
    return decoded;
}

template <typename Field, typename Value>
void append_field(Bytes &bytes, Value value)
{
    Field field{};
    field = value;
    bytes.insert(bytes.end(), std::begin(field.bytes), std::end(field.bytes));
}

void append_id(Bytes &bytes, std::string_view id)
{
    bytes.insert(bytes.end(), id.begin(), id.end());
}

void set_u32(Bytes &bytes, size_t offset, uint32_t value)
{
    u32le_t field{};
    field = value;
    std::copy_n(field.bytes, sizeof(field), bytes.begin() + offset);
}

Bytes make_wav(uint16_t channels, uint16_t bits, const Bytes &payload)
{
    Bytes bytes;
    append_id(bytes, "RIFF");
    append_field<u32le_t>(bytes, 0u);
    append_id(bytes, "WAVEJUNK");
    append_field<u32le_t>(bytes, 1u);
    bytes.insert(bytes.end(), {0x99, 0x00});
    append_id(bytes, "fmt ");
    append_field<u32le_t>(bytes, 16u);
    append_field<u16le_t>(bytes, 1u);
    append_field<u16le_t>(bytes, channels);
    append_field<u32le_t>(bytes, 16000u);
    const uint16_t align = channels * (bits / 8);
    append_field<u32le_t>(bytes, 16000u * align);
    append_field<u16le_t>(bytes, align);
    append_field<u16le_t>(bytes, bits);
    append_id(bytes, "data");
    append_field<u32le_t>(bytes, static_cast<uint32_t>(payload.size()));
    bytes.insert(bytes.end(), payload.begin(), payload.end());
    if (payload.size() % 2)
        bytes.push_back(0);
    append_id(bytes, "JUNK");
    append_field<u32le_t>(bytes, 1u);
    bytes.insert(bytes.end(), {0x55, 0});
    set_u32(bytes, 4, static_cast<uint32_t>(bytes.size() - 8));
    return bytes;
}

Bytes load_mp3(const char *path)
{
    std::ifstream input(path, std::ios::binary);
    REQUIRE(input.good());
    return {std::istreambuf_iterator<char>(input), {}};
}

TEST_CASE("WAV preserves stereo S16 and unsigned mono U8 through sequential padded chunks")
{
    const auto stereo = make_wav(2, 16, {0, 128, 255, 127, 52, 18, 255, 255});
    DecoderTest stereo_job(wav_codec(), stereo);
    stereo_job.source.granularity = 1;
    stereo_job.source.stall_at = 29;
    auto opened = stereo_job.decoder->open({}, stereo_job.operation);
    CHECK(opened.state == ProducerStart::WouldBlock);
    opened = stereo_job.open();
    REQUIRE(opened.error == Error::None);
    CHECK(opened.format == Format{16000, 2});
    CHECK(opened.length_frames == 2);
    const auto decoded = drain(*stereo_job.decoder, opened.format, stereo_job.operation);
    CHECK(decoded.samples == std::vector<int16_t>{-32768, 32767, 4660, -1});
    CHECK(decoded.terminal.flow == Flow::End);
    CHECK(decoded.terminal.integrity == MediaIntegrity::FramingComplete);
    CHECK(stereo_job.source.position == stereo.size());

    const auto mono = make_wav(1, 8, {0, 128, 255});
    DecoderTest mono_job(wav_codec(), mono);
    opened = mono_job.open();
    REQUIRE(opened.error == Error::None);
    CHECK(opened.format == Format{16000, 1});
    CHECK(opened.length_frames == 3);
    const auto unsigned_decoded = drain(*mono_job.decoder, opened.format, mono_job.operation);
    CHECK(unsigned_decoded.samples == std::vector<int16_t>{-32768, 0, 32512});
    CHECK(unsigned_decoded.terminal.flow == Flow::End);
    CHECK(mono_job.source.position == mono.size());
}

TEST_CASE("WAV checks declared bounds, sample alignment, metadata limits and truncated payloads")
{
    auto bytes = make_wav(1, 16, {1, 0, 2, 0});
    Error expected = Error::Decode;
    SUBCASE("chunk extends past RIFF")
    {
        set_u32(bytes, 4, 5);
    }
    SUBCASE("length declared beyond known source")
    {
        bytes.pop_back();
        DecoderTest job(wav_codec(), bytes);
        job.source.length = bytes.size();
        CHECK(job.open().error == Error::Truncated);
        return;
    }
    SUBCASE("container tail truncated on unknown-length source")
    {
        bytes.pop_back();
        DecoderTest job(wav_codec(), bytes);
        const auto opened = job.open();
        REQUIRE(opened.error == Error::None);
        const auto decoded = drain(*job.decoder, opened.format, job.operation);
        CHECK(decoded.samples == std::vector<int16_t>{1, 2});
        CHECK(decoded.terminal.error == Error::Truncated);
        return;
    }
    SUBCASE("audio payload truncated after a usable frame")
    {
        bytes.resize(57);
        DecoderTest job(wav_codec(), bytes);
        const auto opened = job.open();
        REQUIRE(opened.error == Error::None);
        const auto decoded = drain(*job.decoder, opened.format, job.operation);
        CHECK(decoded.samples == std::vector<int16_t>{1});
        CHECK(decoded.terminal.error == Error::Truncated);
        return;
    }
    SUBCASE("misaligned PCM data")
    {
        set_u32(bytes, 50, 3);
    }
    SUBCASE("startup chunk exceeds bounded metadata budget")
    {
        set_u32(bytes, 4, 70000);
        set_u32(bytes, 16, 66000);
        expected = Error::Unsupported;
    }
    DecoderTest job(wav_codec(), bytes);
    CHECK(job.open().error == expected);
}

TEST_CASE("WAV frame seeking clears partial reads and can rewind after validated EOF")
{
    const auto bytes = make_wav(2, 16, {1, 0, 2, 0, 3, 0, 4, 0, 5, 0, 6, 0});
    DecoderTest job(wav_codec(), bytes);
    job.source.seek = SeekCapability::RandomAccess;
    const auto opened = job.open();
    REQUIRE(opened.error == Error::None);
    CHECK(opened.seek == SeekCapability::RandomAccess);
    job.source.stall_at = job.source.position + 3;
    std::array<int16_t, 4> pcm;
    CHECK(job.decoder->read({opened.format, pcm}, job.operation).flow == Flow::WouldBlock);
    CHECK(job.decoder->seek_frames(UINT64_MAX, job.operation).error == Error::Invalid);
    CHECK(job.decoder->seek_frames(1, job.operation).cursor == SeekCursor::Positioned);
    CHECK(job.source.position == 58);
    const auto tail = drain(*job.decoder, opened.format, job.operation);
    CHECK(tail.samples == std::vector<int16_t>{3, 4, 5, 6});
    CHECK(tail.terminal.integrity == MediaIntegrity::FramingComplete);
    CHECK(job.decoder->seek_frames(3, job.operation).cursor == SeekCursor::Positioned);
    CHECK(drain(*job.decoder, opened.format, job.operation).samples.empty());
    CHECK(job.decoder->seek_frames(0, job.operation).cursor == SeekCursor::Positioned);

    job.source.seek_failure = {Error::Source, SeekCursor::Unchanged};
    CHECK(job.decoder->seek_frames(2, job.operation).cursor == SeekCursor::Unchanged);
    CHECK(job.decoder->read({opened.format, std::span(pcm).first(2)}, job.operation).count == 1);
    CHECK(pcm[0] == 1);
    job.source.seek_failure = {Error::Source, SeekCursor::Lost};
    CHECK(job.decoder->seek_frames(2, job.operation).cursor == SeekCursor::Lost);
    CHECK(job.decoder->read({opened.format, pcm}, job.operation).error == Error::Source);

    job.source.seek_failure = {Error::Source, SeekCursor::Unchanged};
    const auto retry = job.decoder->seek_frames(1, job.operation);
    CHECK(retry.error == Error::Source);
    CHECK(retry.cursor == SeekCursor::Lost);
    const auto rejected = job.decoder->seek_frames(UINT64_MAX, job.operation);
    CHECK(rejected.error == Error::Invalid);
    CHECK(rejected.cursor == SeekCursor::Lost);
    CHECK(job.decoder->read({opened.format, pcm}, job.operation).flow == Flow::Failure);

    job.source.seek_failure = {Error::None};
    CHECK(job.decoder->seek_frames(1, job.operation).cursor == SeekCursor::Positioned);
    CHECK(drain(*job.decoder, opened.format, job.operation).samples ==
          std::vector<int16_t>{3, 4, 5, 6});
}

TEST_CASE("MP3 decodes real sequential mono and stereo at their native rates")
{
    for (const auto channels : {1, 2})
    {
        const auto bytes = load_mp3(channels == 1 ? "audio/mono-44100.mp3" : "audio/stereo-22050.mp3");
        DecoderTest contiguous(mp3_codec(), bytes);
        contiguous.source.granularity = SIZE_MAX;
        contiguous.source.length = bytes.size();
        contiguous.source.evidence = EndEvidence::LengthSatisfied;
        const auto expected = contiguous.open();
        REQUIRE(expected.error == Error::None);
        CHECK(expected.format.rate == (channels == 1 ? 44100 : 22050));
        CHECK(expected.format.channels == channels);
        CHECK_FALSE(expected.length_frames);
        const auto full = drain(*contiguous.decoder, expected.format, contiguous.operation);
        REQUIRE(full.terminal.flow == Flow::End);
        CHECK(full.terminal.evidence == EndEvidence::LengthSatisfied);
        CHECK(full.terminal.integrity == MediaIntegrity::Unknown);
        REQUIRE(full.samples.size() > 2000);
        CHECK(std::ranges::any_of(full.samples, [](auto value) { return value > 100; }));
        if (channels == 2)
        {
            bool different = false;
            for (size_t index = 0; index < full.samples.size(); index += 2)
                different |= full.samples[index] != full.samples[index + 1];
            CHECK(different);
        }

        DecoderTest sequential(mp3_codec(), bytes);
        sequential.source.granularity = 1;
        sequential.source.stall_at = 3;
        CHECK(sequential.decoder->open({}, sequential.operation).state == ProducerStart::WouldBlock);
        const auto opened = sequential.open();
        REQUIRE(opened.error == Error::None);
        sequential.source.stalled = false;
        sequential.source.stall_at = sequential.source.position + 5;
        const auto streamed = drain(*sequential.decoder, opened.format, sequential.operation);
        CHECK(streamed.stalls == 1);
        CHECK(streamed.samples == full.samples);
        CHECK(streamed.terminal.flow == Flow::End);
        CHECK(streamed.terminal.evidence == EndEvidence::CloseDelimited);
        CHECK(streamed.terminal.integrity == MediaIntegrity::Unknown);
    }
}

TEST_CASE("concurrent MP3 decoders retain independent workspaces")
{
    const auto mono = load_mp3("audio/mono-44100.mp3");
    const auto stereo = load_mp3("audio/stereo-22050.mp3");
    DecoderTest mono_job(mp3_codec(), mono);
    DecoderTest stereo_job(mp3_codec(), stereo);
    const auto mono_open = mono_job.open();
    const auto stereo_open = stereo_job.open();
    REQUIRE(mono_open.error == Error::None);
    REQUIRE(stereo_open.error == Error::None);
    const auto decode = [](DecoderTest &job, Format format) {
        return drain(*job.decoder, format, job.operation);
    };
    const auto expected_mono = decode(mono_job, mono_open.format);
    const auto expected_stereo = decode(stereo_job, stereo_open.format);
    REQUIRE(expected_mono.terminal.flow == Flow::End);
    REQUIRE(expected_stereo.terminal.flow == Flow::End);

    DecoderTest concurrent_mono(mp3_codec(), mono);
    DecoderTest concurrent_stereo(mp3_codec(), stereo);
    REQUIRE(concurrent_mono.open().error == Error::None);
    REQUIRE(concurrent_stereo.open().error == Error::None);
    std::barrier ready(2);
    Decoded actual_mono;
    Decoded actual_stereo;
    {
        std::jthread first([&] {
            ready.arrive_and_wait();
            actual_mono = decode(concurrent_mono, mono_open.format);
        });
        ready.arrive_and_wait();
        actual_stereo = decode(concurrent_stereo, stereo_open.format);
    }
    CHECK(actual_mono.terminal.flow == Flow::End);
    CHECK(actual_stereo.terminal.flow == Flow::End);
    CHECK(actual_mono.samples == expected_mono.samples);
    CHECK(actual_stereo.samples == expected_stereo.samples);
}

TEST_CASE("MP3 distinguishes a clipped final frame, transport failure and a valid tag")
{
    auto bytes = load_mp3("audio/mono-44100.mp3");
    auto expected = Error::None;
    size_t fail_at = SIZE_MAX;
    SUBCASE("frame payload clipped")
    {
        bytes.resize(bytes.size() - 5);
        expected = Error::Truncated;
    }
    SUBCASE("transport fails inside final frame")
    {
        fail_at = bytes.size() - 5;
        expected = Error::Source;
    }
    SUBCASE("declared transport length not satisfied")
    {
        DecoderTest job(mp3_codec(), bytes);
        job.source.length = bytes.size() + 1;
        const auto opened = job.open();
        REQUIRE(opened.error == Error::None);
        CHECK(drain(*job.decoder, opened.format, job.operation).terminal.error == Error::Truncated);
        return;
    }
    SUBCASE("bounded ID3v1 suffix")
    {
        append_id(bytes, "TAG");
        bytes.resize(bytes.size() + 125, 0);
    }
    SUBCASE("incomplete frame header")
    {
        bytes.push_back(0xff);
        expected = Error::Truncated;
    }
    SUBCASE("midstream native format change")
    {
        const std::array<uint8_t, 4> header{bytes[0], bytes[1],
                                            static_cast<uint8_t>(bytes[2] | 0x04), bytes[3]};
        bytes.insert(bytes.end(), header.begin(), header.end());
        expected = Error::Unsupported;
    }
    DecoderTest job(mp3_codec(), bytes);
    job.source.fail_at = fail_at;
    const auto opened = job.open();
    REQUIRE(opened.error == Error::None);
    const auto decoded = drain(*job.decoder, opened.format, job.operation);
    CHECK_FALSE(decoded.samples.empty());
    CHECK(decoded.terminal.error == expected);
    CHECK(decoded.terminal.flow == (expected == Error::None ? Flow::End : Flow::Failure));
}

TEST_CASE("MP3 bounds ID3 startup and propagates cancellation and typed errors")
{
    auto bytes = load_mp3("audio/stereo-22050.mp3");
    REQUIRE(std::memcmp(bytes.data(), "ID3", 3) == 0);
    SUBCASE("oversized ID3")
    {
        bytes[6] = 0x7f;
        DecoderTest job(mp3_codec(), bytes);
        CHECK(job.open().error == Error::Unsupported);
    }
    SUBCASE("invalid sync-safe ID3")
    {
        bytes[7] = 0x80;
        DecoderTest job(mp3_codec(), bytes);
        CHECK(job.open().error == Error::Decode);
    }
    SUBCASE("source fails during ID3")
    {
        DecoderTest job(mp3_codec(), bytes);
        job.source.fail_at = 6;
        CHECK(job.open().error == Error::Source);
    }
    SUBCASE("cancellation while opening")
    {
        DecoderTest job(mp3_codec(), bytes);
        job.source.stall_at = 6;
        CHECK(job.decoder->open({}, job.operation).state == ProducerStart::WouldBlock);
        job.cancelled.store(true);
        CHECK(job.open().error == Error::Closed);
        CHECK(job.source.position == 6);
    }
    SUBCASE("cancellation with staged frame audio")
    {
        DecoderTest job(mp3_codec(), bytes);
        const auto opened = job.open();
        REQUIRE(opened.error == Error::None);
        job.cancelled.store(true);
        std::array<int16_t, 16> pcm;
        CHECK(job.decoder->read({opened.format, pcm}, job.operation).flow == Flow::Cancelled);
    }
    SUBCASE("startup starvation reaches the deadline")
    {
        DecoderTest job(mp3_codec(), bytes);
        job.source.stall_at = 6;
        CHECK(job.decoder->open({}, job.operation).state == ProducerStart::WouldBlock);
        job.clock.time = job.operation.deadline;
        CHECK(job.open().error == Error::Timeout);
        CHECK(job.source.position == 6);
    }
    SUBCASE("ID3v2 footer remains bounded and validates against its header")
    {
        const auto audio = load_mp3("audio/mono-44100.mp3");
        Bytes tagged{'I', 'D', '3', 4, 0, 0x10, 0, 0, 0, 1, 0x55,
                     '3', 'D', 'I', 4, 0, 0x10, 0, 0, 0, 1};
        tagged.insert(tagged.end(), audio.begin(), audio.end());
        DecoderTest job(mp3_codec(), tagged);
        const auto opened = job.open();
        REQUIRE(opened.error == Error::None);
        CHECK(drain(*job.decoder, opened.format, job.operation).terminal.flow == Flow::End);
        tagged[11] = 0;
        DecoderTest bad_footer(mp3_codec(), tagged);
        CHECK(bad_footer.open().error == Error::Decode);
    }
}

TEST_CASE("codec hints rank content matches and source capabilities take precedence")
{
    const auto match = +[](std::span<const uint8_t> bytes) noexcept { return !bytes.empty(); };
    constexpr std::array<std::string_view, 1> mime{"audio/example"};
    std::array codecs{wav_codec(), mp3_codec()};
    codecs[0].matches = match;
    codecs[0].mime_types = mime;
    codecs[0].required_seek = SeekCapability::RandomAccess;
    codecs[1].matches = match;
    const std::array<uint8_t, 1> prefix{1};
    CHECK(detail::select_codec(codecs, SeekCapability::RandomAccess, true, "mem:a.MP3?x",
                               "", prefix) == &codecs[1]);
    CHECK(detail::select_codec(codecs, SeekCapability::RandomAccess, true, "mem:a.MP3",
                               "Audio/Example; foo=1", prefix) == &codecs[0]);
    CHECK(detail::select_codec(codecs, SeekCapability::Sequential, true, "mem:a.WAV",
                               "Audio/Example", prefix) == &codecs[1]);
    CHECK(detail::select_codec(codecs, SeekCapability::RandomAccess, true, "mem:a.MP3",
                               "Audio/Example", {}) == nullptr);
}

class RecordingSink final : public Sink
{
public:
    SinkOpen open(Format requested, const Operation &) noexcept override
    {
        return {Error::None, requested};
    }
    SinkWrite write(ConstPcmBuffer buffer, const Operation &) noexcept override
    {
        samples.insert(samples.end(), buffer.samples.begin(), buffer.samples.end());
        return {buffer.samples.size() / buffer.format.channels, WriteKind::Progress};
    }
    SinkClose close(const Operation &) noexcept override { return SinkClose::Quiet; }

    std::vector<int16_t> samples;
};

struct ServiceTest
{
    struct Input
    {
        std::span<const uint8_t> bytes;
        SeekCapability seek;
    };

    const std::array<CodecAdapter, 2> codecs{wav_codec(), mp3_codec()};
    const Input input;
    SourceAdapter source;
    RecordingSink *sink = new RecordingSink;
    TestClock *clock = new TestClock;
    ManualRuntime *runtime = new ManualRuntime;
    Domain domain;
    Service service{domain};
    Admin admin = domain.authority();
    Client media;
    Client speech;

    ServiceTest(const Bytes &bytes, Format format, std::span<const ProducerAdapter> producers = {},
                uint32_t psram = 32768, SeekCapability seek = SeekCapability::Sequential)
        : input{bytes, seek},
          source{"mem", {0, 0, 0, sizeof(MemorySource), 0, 0},
                 [](const void *context) noexcept -> std::unique_ptr<ByteSource> {
                     const auto &input = *static_cast<const Input *>(context);
                     auto reader = std::unique_ptr<MemorySource>(
                         new (std::nothrow) MemorySource(input.bytes));
                     if (reader)
                     {
                         reader->granularity = 1;
                         reader->stall_at = 7;
                         reader->seek = input.seek;
                     }
                     return reader;
                 },
                 &input},
          domain(1, {{1, {1, 1, psram, 4096, 0, 16}}, {1, {1, 0, 4096, 4096, 0, 6}},
                     1000000, 1000000, 1000000, 1000000, format, 16, 65536},
                 {std::span(&source, 1), codecs, producers}, std::unique_ptr<Runtime>(runtime),
                 std::unique_ptr<Clock>(clock), std::unique_ptr<Sink>(sink))
    {
        REQUIRE(domain.initialization() == Error::None);
        const auto media_lane = domain.register_client(admin, LaneClass::Media);
        REQUIRE(media_lane.error == Error::None);
        media = media_lane.client;
        const auto speech_lane = domain.register_client(admin, LaneClass::Speech);
        REQUIRE(speech_lane.error == Error::None);
        speech = speech_lane.client;
    }

    ~ServiceTest()
    {
        CHECK(domain.request_shutdown(admin) == Error::None);
        CHECK(pump_until([&] { return domain.shutdown() == Shutdown::Complete; }).is_success());
    }

    template <typename Predicate>
    success_is_true pump_until(Predicate done)
    {
        // Advance render pacing and workers independently of the runner's scheduling.
        constexpr Tick tick_interval = 1000;
        constexpr size_t max_ticks = 2000;
        for (size_t tick = 0; tick < max_ticks; ++tick)
        {
            domain.pump();
            runtime->step_all();
            domain.pump();
            if (done())
                RETURN_SUCCESS_AS_TRUE();
            clock->time += tick_interval;
        }
        RETURN_ERROR_AS_FALSE();
    }

    Status finish(Key key, Client owner)
    {
        REQUIRE(pump_until([&] {
            return service.status(key, owner).status.terminal.has_value();
        }).is_success());
        return service.status(key, owner).status;
    }
};

TEST_CASE("service replays a starved non-seekable probe and follows content over MIME and suffix")
{
    const auto bytes = make_wav(2, 16, {0, 128, 255, 127, 52, 18, 255, 255});
    ServiceTest fixture(bytes, {16000, 2});
    auto result = fixture.service.play(fixture.media,
        {"mem:wrong.mp3", 0, {}, StreamUse::Finite, CodecHints{"audio/mpeg"}});
    REQUIRE(result.error == Error::None);
    CHECK(fixture.domain.usage().media.resources.psram >= fixture.codecs[1].cost.psram);
    const auto status = fixture.finish(result.key, fixture.media);
    CHECK(status.terminal == Terminal::Completed);
    CHECK(status.integrity == MediaIntegrity::FramingComplete);
    CHECK(fixture.sink->samples == std::vector<int16_t>{-32768, 32767, 4660, -1});
    CHECK(fixture.domain.usage().media.resources.psram == 0);

    result = fixture.service.play(fixture.media, {"mem:wrong.mp3", 0, 1});
    REQUIRE(result.error == Error::None);
    CHECK(fixture.finish(result.key, fixture.media).error == Error::Unsupported);
}

TEST_CASE("service routes a probed MP3 and preserves ambiguous media integrity")
{
    const auto bytes = load_mp3("audio/mono-44100.mp3");
    ServiceTest fixture(bytes, {44100, 1});
    const auto admission = fixture.service.play(fixture.media,
        {"mem:untitled", 0, {}, StreamUse::Finite, CodecHints{}});
    REQUIRE(admission.error == Error::None);
    const auto status = fixture.finish(admission.key, fixture.media);
    CHECK(status.terminal == Terminal::Completed);
    CHECK(status.evidence == EndEvidence::CloseDelimited);
    CHECK(status.integrity == MediaIntegrity::Unknown);
    CHECK(status.submitted_frames == fixture.sink->samples.size());
    CHECK(std::ranges::any_of(fixture.sink->samples, [](auto value) { return value > 100; }));
}

TEST_CASE("auto detection reserves the worst codec while explicit WAV fits a smaller budget")
{
    const auto bytes = make_wav(1, 8, {128});
    ServiceTest fixture(bytes, {16000, 1}, {}, 1024);
    CHECK(fixture.service.play(fixture.media,
        {"mem:test.wav", 0, {}, StreamUse::Finite, CodecHints{}}).error == Error::Capacity);
    CHECK(fixture.domain.usage().media.sessions == 0);
    const auto explicit_wav = fixture.service.play(fixture.media, {"mem:test.wav", 0, 0});
    REQUIRE(explicit_wav.error == Error::None);
    CHECK(fixture.finish(explicit_wav.key, fixture.media).terminal == Terminal::Completed);
}

TEST_CASE("generated PCM uses independent lifecycles and reserved speech capacity")
{
    const std::array<int16_t, 6> samples{1, -1, 2, -2, 3, -3};
    const Tone tone{{16000, 2}, 1000, 4096, {}};
    const PcmMemory memory{{16000, 2}, samples};
    const std::array producers{tone_producer(tone), memory_pcm_producer(memory)};
    const Bytes bytes;
    ServiceTest fixture(bytes, tone.format, producers);
    const auto tone_job = fixture.service.play(fixture.media, {"tone", 0});
    REQUIRE(tone_job.error == Error::None);
    REQUIRE(fixture.pump_until([&] {
        return fixture.service.status(tone_job.key, fixture.media).status.submitted_frames >= 16;
    }).is_success());
    CHECK(fixture.sink->samples[0] == -tone.amplitude);
    CHECK(fixture.sink->samples[0] == fixture.sink->samples[1]);
    CHECK(fixture.service.pause(tone_job.key, fixture.media) == Error::None);

    const auto speech_job = fixture.service.play(fixture.speech, {"pcm", 1});
    REQUIRE(speech_job.error == Error::None);
    CHECK(fixture.finish(speech_job.key, fixture.speech).submitted_frames == 3);
    CHECK(std::ranges::equal(std::span(fixture.sink->samples).last(samples.size()), samples));
    CHECK(fixture.domain.usage().media.sessions == 1);
    CHECK(fixture.service.stop(tone_job.key, fixture.media) == Error::None);
    CHECK(fixture.finish(tone_job.key, fixture.media).terminal == Terminal::Stopped);
}

TEST_CASE("full capacity replacement retains the old MP3 claim until worker cleanup")
{
    const auto bytes = load_mp3("audio/mono-44100.mp3");
    const Tone tone{{44100, 1}, 1000, 4096, 32};
    const std::array producers{tone_producer(tone)};
    ServiceTest fixture(bytes, tone.format, producers);
    const auto decoded = fixture.service.play(fixture.media, {"mem:mono.mp3", 0, 1});
    REQUIRE(decoded.error == Error::None);
    REQUIRE(fixture.pump_until([&] {
        return fixture.service.status(decoded.key, fixture.media).status.submitted_frames != 0;
    }).is_success());
    const auto claim = fixture.domain.usage().media.resources.psram;
    const auto generated = fixture.service.replace(decoded.key, fixture.media, {"tone", 0});
    REQUIRE(generated.error == Error::None);
    CHECK(fixture.domain.usage().media.resources.psram == claim);
    CHECK(fixture.finish(generated.key, fixture.media).submitted_frames == 32);
    CHECK(fixture.service.status(decoded.key, fixture.media).status.terminal == Terminal::Replaced);
    CHECK(fixture.domain.usage().media.sessions == 0);
}

TEST_CASE("service seeks a paused WAV generation without sending its previously buffered PCM")
{
    const auto bytes = make_wav(2, 16, {1, 0, 2, 0, 3, 0, 4, 0, 5, 0, 6, 0});
    ServiceTest fixture(bytes, {32000, 1}, {}, 32768, SeekCapability::RandomAccess);
    const auto first = fixture.service.play(fixture.media,
        {"mem:track.wav", 0, 0, StreamUse::Finite, {}, ChannelMap::Right});
    REQUIRE(first.error == Error::None);
    REQUIRE(fixture.service.pause(first.key, fixture.media) == Error::None);
    REQUIRE(fixture.pump_until([&] {
        return fixture.service.status(first.key, fixture.media).status.native_format.rate != 0;
    }).is_success());
    const auto native = fixture.service.status(first.key, fixture.media).status;
    CHECK(native.native_format == Format{16000, 2});
    CHECK(native.length_frames == 3);
    CHECK(fixture.service.seek(first.key, fixture.speech, 1).error == Error::Unauthorized);
    CHECK(fixture.service.seek(first.key, fixture.media, 4).error == Error::Invalid);
    CHECK(fixture.service.set_gain(first.key, fixture.media, {500}) == Error::None);
    const auto new_seek = fixture.service.seek(first.key, fixture.media, 1);
    REQUIRE(new_seek.error == Error::None);
    CHECK(new_seek.key.generation == first.key.generation + 1);
    CHECK(fixture.service.stop(first.key, fixture.media) == Error::Stale);
    CHECK(fixture.finish(first.key, fixture.media).terminal == Terminal::Seeked);
    REQUIRE(fixture.pump_until([&] {
        const auto status = fixture.service.status(new_seek.key, fixture.media).status;
        return status.state == State::Paused && status.native_format.rate != 0;
    }).is_success());
    CHECK(fixture.sink->samples.empty());
    CHECK(fixture.domain.route_status().epoch == 1);
    CHECK(fixture.service.status(new_seek.key, fixture.media).status.gain.permille == 500);
    REQUIRE(fixture.service.resume(new_seek.key, fixture.media) == Error::None);
    CHECK(fixture.finish(new_seek.key, fixture.media).submitted_frames == 4);
    CHECK(fixture.sink->samples == std::vector<int16_t>{2, 3, 3, 3});
}

TEST_CASE("service refuses seeks on sequential WAV without superseding the session")
{
    const auto bytes = make_wav(1, 8, {128, 255});
    ServiceTest fixture(bytes, {16000, 1});
    const auto first = fixture.service.play(fixture.media, {"mem:track.wav", 0, 0});
    REQUIRE(first.error == Error::None);
    REQUIRE(fixture.service.pause(first.key, fixture.media) == Error::None);
    REQUIRE(fixture.pump_until([&] {
        return fixture.service.status(first.key, fixture.media).status.native_format.rate != 0;
    }).is_success());
    CHECK(fixture.service.seek(first.key, fixture.media, 1).error == Error::Unsupported);
    REQUIRE(fixture.service.resume(first.key, fixture.media) == Error::None);
    CHECK(fixture.finish(first.key, fixture.media).terminal == Terminal::Completed);
    CHECK(fixture.sink->samples == std::vector<int16_t>{0, 32512});
}
} // namespace
