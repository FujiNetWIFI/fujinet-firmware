#include <doctest/doctest.h>

#include "NDevice/NDevice.h"
#include "NDevice/ImageParser.h"
#include "ImageConversion.h"
#include "sioNetworkStubs.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <thread>
#include <vector>

// Built into ndevice_tests, which provides main() and the stubs.

namespace
{
const char *const SPEC_GR9 = "format=atari-gr9";
const char *const SPEC_THUMB = "format=atari-thumb";

std::string read_corpus(const char *name)
{
    std::string path = std::string(IMAGE_CORPUS_DIR) + "/" + name;
    std::string bytes;
    FILE *file = fopen(path.c_str(), "rb");
    REQUIRE_MESSAGE(file != nullptr, path);
    char chunk[4096];
    size_t got;
    while ((got = fread(chunk, 1, sizeof(chunk), file)) > 0)
        bytes.append(chunk, got);
    fclose(file);
    return bytes;
}

class StringSource : public ImageSource
{
    const std::string &_bytes;
    size_t _pos = 0;

public:
    explicit StringSource(const std::string &bytes) : _bytes(bytes) {}
    size_t read(uint8_t *buf, size_t max) override
    {
        size_t count = std::min(max, _bytes.size() - _pos);
        memcpy(buf, _bytes.data() + _pos, count);
        _pos += count;
        return count;
    }
};

// The packet the library makes of the same bytes, with no protocol in between.
std::string direct_packet(const std::string &bytes, const char *text)
{
    ImageSpec spec;
    REQUIRE(spec.parse(text) == IMAGE_ERROR::NONE);
    StringSource source(bytes);
    ImageConversion job(source, spec);
    std::atomic<bool> never{false};
    REQUIRE(job.run(never) == IMAGE_ERROR::NONE);
    return std::string(reinterpret_cast<const char *>(job.data()), job.size());
}

// Serves a body in small chunks, with polls that find nothing while still connected.
// Only the worker calls it while a conversion runs.
class StreamProtocol : public NetworkProtocol
{
public:
    std::string receiveData, transmitData, specialData;
    nDevStatus_t reportedError = NDEV_STATUS::SUCCESS;
    bool endless = false;
    std::atomic<int> interruptStatuses{0};

    StreamProtocol(std::string body, size_t chunk = 700, int stalls = 5)
        : NetworkProtocol(&receiveData, &transmitData, &specialData), _body(std::move(body)),
          _chunk(chunk), _stalls(stalls)
    {
        receiveBuffer = &receiveData;
        transmitBuffer = &transmitData;
    }

    fujiError_t read(unsigned short len) override
    {
        size_t count = std::min({size_t{len}, _chunk, _body.size() - _pos});
        receiveData.append(_body, _pos, count);
        _pos += count;
        return FUJI_ERROR::NONE;
    }

    fujiError_t status(NetworkStatus *netStatus) override
    {
        if (fromInterrupt)
            interruptStatuses++;
        netStatus->connected = endless || _pos < _body.size();
        netStatus->error = reportedError;
        return FUJI_ERROR::NONE;
    }

    size_t available() override
    {
        if (endless || _pos >= _body.size())
            return 0;
        // Every other poll finds nothing, and the first few do.
        if (_stalls > 0 || (_polls++ & 1) != 0)
        {
            _stalls--;
            return 0;
        }
        return std::min(_chunk, _body.size() - _pos);
    }

private:
    std::string _body;
    size_t _chunk;
    int _stalls;
    unsigned _polls = 0;
    size_t _pos = 0;
};

NetworkStatus wait_until_settled(NParser &parser)
{
    for (int tries = 0; tries < 1000; tries++)
    {
        NetworkStatus netStatus = parser.status();
        if (!netStatus.connected)
            return netStatus;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    FAIL("conversion did not finish");
    return NetworkStatus();
}

struct ParserRig
{
    NResponseBuffer response;
    StreamProtocol protocol;
    ImageParser parser;

    explicit ParserRig(std::string body)
        : protocol(std::move(body)), parser(&protocol, response)
    {
    }
};

std::string drain(NParser &parser)
{
    std::string all, piece;
    while (parser.read(piece, 1000) == FUJI_ERROR::NONE)
        all += piece;
    return all;
}
} // namespace

TEST_CASE("an image reads back as the library's own packet")
{
    std::string body = read_corpus("jpeg_odd_333x197.jpg");
    ParserRig rig(body);
    REQUIRE(rig.parser.setQuery(SPEC_GR9).is_success());

    NetworkStatus first = rig.parser.status();
    CHECK(first.connected == 1);
    CHECK(first.error == NDEV_STATUS::SUCCESS);
    CHECK(rig.parser.available() == 0);

    NetworkStatus settled = wait_until_settled(rig.parser);
    CHECK(settled.error == NDEV_STATUS::SUCCESS);

    std::string expected = direct_packet(body, SPEC_GR9);
    CHECK(rig.parser.available() == expected.size());
    CHECK(drain(rig.parser) == expected);

    CHECK(rig.parser.available() == 0);
    NetworkStatus drained = rig.parser.status();
    CHECK(drained.connected == 0);
    CHECK(drained.error == NDEV_STATUS::END_OF_FILE);
    std::string piece;
    CHECK(rig.parser.read(piece, 10) == FUJI_ERROR::UNSPECIFIED);
}

TEST_CASE("a READ during the conversion waits for it")
{
    std::string body = read_corpus("jpeg_odd_333x197.jpg");
    ParserRig rig(body);
    REQUIRE(rig.parser.setQuery(SPEC_GR9).is_success());

    std::string piece;
    REQUIRE(rig.parser.read(piece, 100) == FUJI_ERROR::NONE);
    CHECK(piece == direct_packet(body, SPEC_GR9).substr(0, 100));
}

TEST_CASE("with no description the job is mono at its default size")
{
    std::string body = read_corpus("png_tiny_64x48.png");
    ParserRig rig(body);
    CHECK(wait_until_settled(rig.parser).error == NDEV_STATUS::SUCCESS);
    CHECK(rig.parser.available() == 2400);
    CHECK(drain(rig.parser) == direct_packet(body, ""));
}

TEST_CASE("the description is set before the conversion starts")
{
    std::string body = read_corpus("png_tiny_64x48.png");
    {
        ParserRig rig(body);
        CHECK(rig.parser.setQuery("bogus").is_error());
        CHECK(rig.parser.setQuery("palette=atari").is_error()); // 256 colors, none chosen
        CHECK(wait_until_settled(rig.parser).error == NDEV_STATUS::SUCCESS);
        CHECK(rig.parser.available() == 2400); // still mono
    }
    {
        ParserRig rig(body);
        CHECK(rig.parser.setQuery("size=8,8;fit=contain").is_success());
        // refused whole, so the size stands
        CHECK(rig.parser.setQuery("bg=148").is_error());
        CHECK(wait_until_settled(rig.parser).error == NDEV_STATUS::SUCCESS);
        CHECK(rig.parser.available() == 8);
        CHECK(rig.parser.setQuery("size=8,8;fit=contain").is_error()); // job under way
    }
    {
        ParserRig rig(body);
        REQUIRE(rig.parser.setQuery("size=8,8;fit=contain").is_success());
        REQUIRE(rig.parser.setQuery(SPEC_GR9).is_success()); // replaces the description
        CHECK(wait_until_settled(rig.parser).error == NDEV_STATUS::SUCCESS);
        CHECK(rig.parser.available() == 7680);
    }
    {
        ParserRig rig(body);
        REQUIRE(rig.parser.setQuery(SPEC_GR9).is_success());
        CHECK(rig.parser.parse().is_error());
        rig.parser.status();
        CHECK(rig.parser.setQuery(SPEC_THUMB).is_error()); // job under way
        CHECK(rig.parser.setQuery("").is_error());
    }
    {
        ParserRig rig(body);
        REQUIRE(rig.parser.setQuery(SPEC_THUMB).is_success());
        CHECK(wait_until_settled(rig.parser).error == NDEV_STATUS::SUCCESS);
        CHECK(rig.parser.available() == 45);
    }
}

TEST_CASE("something that is not an image is unsupported media")
{
    ParserRig rig(read_corpus("bad_unknown.bin"));
    REQUIRE(rig.parser.setQuery(SPEC_GR9).is_success());

    NetworkStatus netStatus = wait_until_settled(rig.parser);
    CHECK(netStatus.error == NDEV_STATUS::UNSUPPORTED_MEDIA);
    CHECK(rig.parser.available() == 0);
    std::string piece;
    CHECK(rig.parser.read(piece, 10) == FUJI_ERROR::UNSPECIFIED);
}

TEST_CASE("a broken image is a general error")
{
    ParserRig rig(read_corpus("bad_png_truncated.png"));
    REQUIRE(rig.parser.setQuery(SPEC_GR9).is_success());
    CHECK(wait_until_settled(rig.parser).error == NDEV_STATUS::GENERAL);
}

TEST_CASE("the protocol's error passes through unchanged")
{
    ParserRig rig("<html><body>404 Not Found</body></html>");
    rig.protocol.reportedError = NDEV_STATUS::FILE_NOT_FOUND;
    REQUIRE(rig.parser.setQuery(SPEC_GR9).is_success());

    CHECK(wait_until_settled(rig.parser).error == NDEV_STATUS::FILE_NOT_FOUND);
}

TEST_CASE("stop ends a conversion that would never finish")
{
    NResponseBuffer response;
    StreamProtocol protocol("");
    protocol.endless = true;
    ImageParser parser(&protocol, response);
    REQUIRE(parser.setQuery(SPEC_GR9).is_success());

    CHECK(parser.status().connected == 1);
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    CHECK(parser.status().connected == 1);

    auto began = std::chrono::steady_clock::now();
    parser.stop();
    CHECK(std::chrono::steady_clock::now() - began < std::chrono::seconds(1));
    CHECK(parser.status().connected == 0);
    parser.stop(); // idempotent
}

TEST_CASE("destroying a parser mid-conversion is safe")
{
    NResponseBuffer response;
    StreamProtocol protocol("");
    protocol.endless = true;
    auto parser = std::make_unique<ImageParser>(&protocol, response);
    REQUIRE(parser->setQuery(SPEC_GR9).is_success());
    parser->status();
    parser.reset();
}

namespace
{
class ImageNDevice : public NDevice
{
public:
    using NDevice::_parser;
    using NDevice::_protocol;
    using NDevice::fujicore_available;
    using NDevice::fujicore_read;
    using NDevice::fujicore_set_parser;
    using NDevice::fujicore_status;
    using NDevice::fujidev_close;
    using NDevice::fujidev_set_query;
    using NDevice::readAck;

    void sio_status(const FujiSIOPacket &) override {}
    void sio_process(const FujiSIOPacket &) override {}
};

NDeviceStatus wait_for_device(ImageNDevice &dev, NDeviceStatus now)
{
    for (int tries = 0; tries < 1000 && now.conn != 0; tries++)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        now = dev.fujicore_status();
    }
    return now;
}
} // namespace

TEST_CASE("the N: device converts through SET_PARSER, QUERY, STATUS and READ")
{
    std::string body = read_corpus("jpeg_odd_333x197.jpg");
    ImageNDevice dev;
    dev._protocol = std::make_unique<StreamProtocol>(body);
    REQUIRE(dev.fujicore_set_parser(PARSER::IMAGE).is_success());

    // the interrupt poll between SET_PARSER and QUERY must not start the job
    dev._parser->setFromInterrupt(true);
    CHECK(dev.fujicore_status().avail == 0);
    dev._parser->setFromInterrupt(false);

    FujiSIOPacket packet;
    packet.frame.comnd = CMD::NET_QUERY;
    bus = {};
    bus.incoming = std::string("format=atari-gr9;size=80,220;fit=contain;header");
    dev.fujidev_set_query(packet);
    CHECK(bus.success == 1);
    CHECK(bus.error == 0);

    NDeviceStatus first = dev.fujicore_status();
    CHECK(first.conn == 1);
    CHECK(first.avail == 0);

    NDeviceStatus now = wait_for_device(dev, first);
    std::string expected =
        direct_packet(body, "format=atari-gr9;size=80,220;fit=contain;header");
    CHECK(now.err == NDEV_STATUS::SUCCESS);
    CHECK(now.avail == expected.size());
    CHECK(expected.size() == 8 + 80 * 4 / 8 * 220);

    ByteBuffer buf;
    REQUIRE(dev.fujicore_read(buf, 65535).is_success());
    CHECK(std::string(buf.begin(), buf.end()) == expected);
    CHECK(dev.fujicore_status().err == NDEV_STATUS::END_OF_FILE);

    // a QUERY once the job has started is refused
    bus = {};
    bus.incoming = std::string("size=8,8;fit=contain");
    dev.fujidev_set_query(packet);
    CHECK(bus.error == 1);
    CHECK(bus.success == 0);
}

TEST_CASE("the N: device refuses a bad description and keeps the last good one")
{
    std::string body = read_corpus("png_tiny_64x48.png");
    ImageNDevice dev;
    dev._protocol = std::make_unique<StreamProtocol>(body);
    REQUIRE(dev.fujicore_set_parser(PARSER::IMAGE).is_success());

    FujiSIOPacket packet;
    packet.frame.comnd = CMD::NET_QUERY;
    bus = {};
    bus.incoming = std::string("size=8,8;fit=contain");
    dev.fujidev_set_query(packet);
    CHECK(bus.success == 1);

    for (const char *bad : {"bogus", "fit=1", "palette=atari", "format=atari-gr8;bg=1"})
    {
        CAPTURE(bad);
        bus = {};
        bus.incoming = std::string(bad);
        dev.fujidev_set_query(packet);
        CHECK(bus.error == 1);
        CHECK(bus.success == 0);
    }

    NDeviceStatus now = wait_for_device(dev, dev.fujicore_status());
    CHECK(now.err == NDEV_STATUS::SUCCESS);
    CHECK(now.avail == 8);
    bus = {};
}

TEST_CASE("the interrupt poll leaves the protocol alone while the worker runs")
{
    ImageNDevice dev;
    auto endless = std::make_unique<StreamProtocol>("");
    endless->endless = true;
    StreamProtocol &protocol = *endless;
    dev._protocol = std::move(endless);
    REQUIRE(dev.fujicore_set_parser(PARSER::IMAGE).is_success());

    dev._parser->setFromInterrupt(true);
    CHECK_FALSE(protocol.fromInterrupt);
    dev._parser->setFromInterrupt(false);

    CHECK(dev.fujicore_status().conn == 1);
    auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(200);
    while (std::chrono::steady_clock::now() < until)
    {
        dev.readAck = 0; // long enough ago that the poll is due
        CHECK_FALSE(dev.poll_interrupt());
    }
    dev._parser->stop();
    CHECK(protocol.interruptStatuses == 0);
}

TEST_CASE("CLOSE with a worker still running stops it first")
{
    FujiSIOPacket packet;
    ImageNDevice busy;
    auto endless = std::make_unique<StreamProtocol>("");
    endless->endless = true;
    busy._protocol = std::move(endless);
    REQUIRE(busy.fujicore_set_parser(PARSER::IMAGE).is_success());
    REQUIRE(busy._parser->setQuery(SPEC_GR9).is_success());
    busy.fujicore_status();
    busy.fujidev_close(packet);
    CHECK(busy._parser == nullptr);
}
