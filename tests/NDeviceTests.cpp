#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "NDevice/NDevice.h"
#include "NDevice/NParser.h"
#include "NDevice/JSONParser.h"
#include "NDevice/HTMLParser.h"
#include "NDevice/XMLParser.h"
#include "sioNetworkStubs.h"
#include "fn_query_flags.h"

#include <typeinfo>

// The shared NDevice, with no bus subclass on top.
class TestableNDevice : public NDevice
{
public:
    using NDevice::fujicore_set_query;
    using NDevice::fujicore_set_parser;
    using NDevice::fujicore_set_prefix;
    using NDevice::fujidev_write;
    using NDevice::_parser;
    using NDevice::_protocol;
    using NDevice::_response;
    using NDevice::receiveBuffer;
    using NDevice::fujicore_read;
    using NDevice::fujicore_status;
    using NDevice::fujicore_available;
    using NDevice::fujicore_seek;
    using NDevice::fujicore_tell;
    using NDevice::fujidev_do_parse;
    using NDevice::fujidev_close;
    using NDevice::prefix;

    // The test build's virtualDevice is SIO's; these hooks are never called here.
    void sio_status(const FujiSIOPacket &) override {}
    void sio_process(const FujiSIOPacket &) override {}
};

// --------------------------------------------------------------------------------
// A QUERY's flags byte goes to the parser, which may refuse it.
// --------------------------------------------------------------------------------

// Refuses every flags byte but takes the query itself.
class FlagRefusingParser : public NParser
{
public:
    explicit FlagRefusingParser(NResponseBuffer &response) : NParser(nullptr, response) {}
    error_is_true setQueryParam(uint8_t) override { RETURN_ERROR_AS_TRUE(); }
    error_is_true setQuery(const std::string &) override { RETURN_SUCCESS_AS_FALSE(); }
    fujiError_t read(std::string &, size_t) override { return FUJI_ERROR::UNSPECIFIED; }
    fujiError_t write(std::string &) override { return FUJI_ERROR::UNSPECIFIED; }
    size_t available() override { return 0; }
    off_t seek(off_t, int) override { return -1; }
};

TEST_CASE("a QUERY whose flags byte the parser refuses fails (#1697)")
{
    TestableNDevice dev;
    dev._parser = std::make_unique<FlagRefusingParser>(dev._response);

    CHECK(dev.fujicore_set_query("/a", FN_QUERY_OUTPUT_ASCII).is_error());
    CHECK(dev.fujicore_set_query("/a", 0).is_success()); // no flags byte: nothing to refuse
}

// --------------------------------------------------------------------------------
// A WRITE of zero bytes, which DOS COPY sends to set a file's length.
// --------------------------------------------------------------------------------

// An open channel the zero-byte write never reaches.
class OpenProtocol : public NetworkProtocol
{
public:
    OpenProtocol() : NetworkProtocol(nullptr, nullptr, nullptr) {}
    size_t available() override { return 0; }
};

static void write_nothing(TestableNDevice &dev)
{
    FujiSIOPacket packet;
    packet.frame.comnd = CMD::NET_WRITE;
    packet.frame.aux1 = 0;
    packet.frame.aux2 = 0;

    bus = {};
    dev.fujidev_write(packet);
}

TEST_CASE("a WRITE of zero bytes on an open channel succeeds")
{
    TestableNDevice dev;
    dev._protocol = std::make_unique<OpenProtocol>();

    write_nothing(dev);

    CHECK(bus.success == 1);
    CHECK(bus.error == 0);
}

TEST_CASE("a WRITE of zero bytes with nothing open fails")
{
    TestableNDevice dev;

    write_nothing(dev);

    CHECK(bus.success == 0);
    CHECK(bus.error == 1);
}

// --------------------------------------------------------------------------------
// SET PREFIX, against the real URL and path helpers.
// --------------------------------------------------------------------------------

static std::string prefix_after(const std::string &start, const std::string &path)
{
    TestableNDevice dev;
    dev.prefix = start;
    CHECK(dev.fujicore_set_prefix(path).is_success());
    return dev.prefix;
}

TEST_CASE("an absolute path replaces the path and keeps the host (#2211)")
{
    CHECK(prefix_after("/a/", "/b") == "/b/");
    CHECK(prefix_after("TNFS://host/a/", "/b") == "TNFS://host/b/");
    CHECK(prefix_after("SMB://u:pw@host:445/share/d/", "/b") == "SMB://u:pw@host:445/b/");
    CHECK(prefix_after("SD:/dir/", "/b") == "SD:/b/");
}

TEST_CASE("a bare / goes back to the host")
{
    CHECK(prefix_after("TNFS://host/a/b/", "/") == "TNFS://host/");
    CHECK(prefix_after("/a/b/", "/") == "/");
}

TEST_CASE("a relative path is appended to the prefix")
{
    CHECK(prefix_after("TNFS://host/a/", "c") == "TNFS://host/a/c/");
    CHECK(prefix_after("/a/", "c") == "/a/c/");
    CHECK(prefix_after("", "c") == "c/");
    CHECK(prefix_after("TNFS://host/a/b/", "..") == "TNFS://host/a/");
}

TEST_CASE("the SpartaDOS < and > go to the parent and the host (#2265)")
{
    for (const char *parent : {"<", "</"})
    {
        CHECK(prefix_after("TNFS://host/a/b/", parent) == "TNFS://host/a/");
        CHECK(prefix_after("/a/b/", parent) == "/a/");
    }
    for (const char *host : {">", ">/"})
    {
        CHECK(prefix_after("TNFS://host/a/b/", host) == "TNFS://host/");
        CHECK(prefix_after("/a/b/", host) == "/");
    }
}

TEST_CASE("a full URL replaces the prefix")
{
    CHECK(prefix_after("TNFS://host/a/", "SMB://other/d") == "SMB://other/d/");
}

TEST_CASE("an empty path clears the prefix")
{
    CHECK(prefix_after("TNFS://host/a/", "") == "");
}

// --------------------------------------------------------------------------------
// The document parsers end values in the bus's EOL (#2334).
// --------------------------------------------------------------------------------

static std::string eol_given_to(parserMode_t mode)
{
    TestableNDevice dev;
    parser_eol.clear();
    REQUIRE(dev.fujicore_set_parser(mode).is_success());
    return parser_eol;
}

TEST_CASE("the JSON, HTML and XML parsers end values in the Atari's $9B (#2334)")
{
    CHECK(eol_given_to(PARSER::JSON) == "\x9b");
    CHECK(eol_given_to(PARSER::HTML) == "\x9b");
    CHECK(eol_given_to(PARSER::XML) == "\x9b");
}

// --------------------------------------------------------------------------------
// The response a query leaves
// --------------------------------------------------------------------------------

// A query parser stand-in: a query answers "answer to <query>".
class FakeQueryParser : public NParser
{
public:
    bool _responseAtParse = false;

    explicit FakeQueryParser(NResponseBuffer &response) : NParser(nullptr, response) {}

    error_is_true setQuery(const std::string &query) override
    {
        _response.set("answer to " + query);
        RETURN_SUCCESS_AS_FALSE();
    }

    error_is_true parse() override
    {
        _responseAtParse = _response.holdsResponse();
        RETURN_SUCCESS_AS_FALSE();
    }
};

class BufferedProtocol : public NetworkProtocol
{
public:
    std::string rx, tx, sp;
    BufferedProtocol() : NetworkProtocol(&rx, &tx, &sp) { receiveBuffer = &rx; }
    size_t available() override { return 0; }
    fujiError_t status(NetworkStatus *ns) override
    {
        ns->connected = true;
        ns->error = NDEV_STATUS::SUCCESS;
        return FUJI_ERROR::NONE;
    }
};

static std::string read_text(TestableNDevice &dev, size_t length)
{
    ByteBuffer buf;
    REQUIRE(dev.fujicore_read(buf, length).is_success());
    return std::string(buf.begin(), buf.end());
}

static FakeQueryParser &install_fake(TestableNDevice &dev)
{
    dev._protocol = std::make_unique<BufferedProtocol>();
    auto parser = std::make_unique<FakeQueryParser>(dev._response);
    FakeQueryParser &ref = *parser;
    dev._parser = std::move(parser);
    return ref;
}

TEST_CASE("a query's result is served from the response, not the stream")
{
    TestableNDevice dev;
    install_fake(dev);
    static_cast<BufferedProtocol *>(dev._protocol.get())->rx = "stream bytes";

    REQUIRE(dev.fujicore_set_query("abc", 0).is_success());
    CHECK(dev.fujicore_available() == 13);
    CHECK(read_text(dev, 6) == "answer");
    CHECK(dev.fujicore_available() == 7);
    CHECK(dev.fujicore_status().avail == 7);
    CHECK(dev.fujicore_status().err == NDEV_STATUS::SUCCESS);
    CHECK(read_text(dev, 100) == " to abc");

    // Drained: a read fails and STATUS says end of file; the stream is untouched.
    ByteBuffer buf;
    CHECK(dev.fujicore_read(buf, 1).is_error());
    CHECK(dev.fujicore_status().avail == 0);
    CHECK(dev.fujicore_status().err == NDEV_STATUS::END_OF_FILE);
    CHECK(static_cast<BufferedProtocol *>(dev._protocol.get())->rx == "stream bytes");
}

TEST_CASE("a second query replaces the response instead of adding to it")
{
    TestableNDevice dev;
    install_fake(dev);

    REQUIRE(dev.fujicore_set_query("one", 0).is_success());
    REQUIRE(dev.fujicore_set_query("two", 0).is_success());
    CHECK(read_text(dev, 100) == "answer to two");
}

TEST_CASE("seek and tell work within the response")
{
    TestableNDevice dev;
    install_fake(dev);
    REQUIRE(dev.fujicore_set_query("abc", 0).is_success());

    CHECK(dev.fujicore_tell() == 0);
    REQUIRE(dev.fujicore_seek(10).is_success());
    CHECK(dev.fujicore_tell() == 10);
    CHECK(read_text(dev, 100) == "abc");
    CHECK(dev.fujicore_tell() == 13);

    CHECK(dev.fujicore_seek(14).is_error());
    CHECK(dev.fujicore_tell() == 13); // unchanged
    REQUIRE(dev.fujicore_seek(0).is_success());
    CHECK(read_text(dev, 6) == "answer");
}

TEST_CASE("PARSE, CLOSE and choosing a parser clear the response")
{
    FujiSIOPacket packet;

    {
        TestableNDevice dev;
        FakeQueryParser &fake = install_fake(dev);
        REQUIRE(dev.fujicore_set_query("abc", 0).is_success());
        dev.fujidev_do_parse(packet);
        CHECK_FALSE(fake._responseAtParse);
        CHECK_FALSE(dev._response.holdsResponse());
    }
    {
        TestableNDevice dev;
        install_fake(dev);
        REQUIRE(dev.fujicore_set_query("abc", 0).is_success());
        dev.fujidev_close(packet);
        CHECK_FALSE(dev._response.holdsResponse());
    }
    {
        TestableNDevice dev;
        install_fake(dev);
        REQUIRE(dev.fujicore_set_query("abc", 0).is_success());
        REQUIRE(dev.fujicore_set_parser(PARSER::JSON).is_success());
        CHECK_FALSE(dev._response.holdsResponse());
    }
}

TEST_CASE("a rejected parser mode leaves the response alone")
{
    TestableNDevice dev;
    install_fake(dev);
    REQUIRE(dev.fujicore_set_query("abc", 0).is_success());

    CHECK(dev.fujicore_set_parser(static_cast<parserMode_t>(99)).is_error());
    CHECK(dev._response.holdsResponse());
}

// --------------------------------------------------------------------------------
// A document parser over the previous query's value, and back
// --------------------------------------------------------------------------------

// Sets the value the stub document parsers report for the last query; clears it on exit.
struct QueryValueGuard
{
    explicit QueryValueGuard(std::optional<std::string> value) { parser_raw_value = std::move(value); }
    ~QueryValueGuard() { parser_raw_value = std::nullopt; }
};

template <class ParserType> static bool is_parser(const NParser *parser)
{
    return parser != nullptr && typeid(*parser) == typeid(ParserType);
}

TEST_CASE("a document mode after a query chains over it and clears the response")
{
    QueryValueGuard guard("value");

    auto check_chain = [](parserMode_t mode, auto is_expected)
    {
        TestableNDevice dev;
        auto proto = std::make_unique<BufferedProtocol>();
        BufferedProtocol *proto_raw = proto.get();
        dev._protocol = std::move(proto);
        dev._response.set("old answer");
        dev._parser = std::make_unique<XMLParser>(proto_raw, dev._response);
        NParser *old = dev._parser.get();

        REQUIRE(dev.fujicore_set_parser(mode).is_success());
        CHECK(is_expected(dev._parser.get()));
        CHECK(dev._parser->outer() == old);
        CHECK_FALSE(dev._response.holdsResponse());
    };

    check_chain(PARSER::JSON, is_parser<JSONParser>);
    check_chain(PARSER::HTML, is_parser<HTMLParser>);
    check_chain(PARSER::XML, is_parser<XMLParser>);
}

TEST_CASE("choosing the outer parser's mode restores that exact parser")
{
    QueryValueGuard guard("value");
    TestableNDevice dev;
    dev._protocol = std::make_unique<BufferedProtocol>();
    dev._parser = std::make_unique<XMLParser>(dev._protocol.get(), dev._response);
    NParser *old = dev._parser.get();

    REQUIRE(dev.fujicore_set_parser(PARSER::HTML).is_success());
    dev._response.set("inner answer");
    REQUIRE(dev.fujicore_set_parser(PARSER::XML).is_success());
    CHECK(dev._parser.get() == old);
    CHECK_FALSE(dev._response.holdsResponse());
    CHECK(dev._parser->outer() == nullptr);
}

TEST_CASE("a chain nests and each restore pops one level")
{
    QueryValueGuard guard("<a/>");
    TestableNDevice dev;
    dev._protocol = std::make_unique<BufferedProtocol>();
    auto outer = std::make_unique<JSONParser>(dev._protocol.get(), dev._response);
    NParser *json = outer.get();
    dev._parser = std::make_unique<HTMLParser>(dev._protocol.get(), dev._response);
    NParser *html = dev._parser.get();
    html->setOuter(std::move(outer));

    REQUIRE(dev.fujicore_set_parser(PARSER::XML).is_success());
    CHECK(dev._parser->outer() == html);
    CHECK(html->outer() == json);

    REQUIRE(dev.fujicore_set_parser(PARSER::HTML).is_success());
    CHECK(dev._parser.get() == html);
    REQUIRE(dev.fujicore_set_parser(PARSER::JSON).is_success());
    CHECK(dev._parser.get() == json);
}

TEST_CASE("no query yet gives a fresh parser with no chain")
{
    QueryValueGuard guard(std::nullopt);
    TestableNDevice dev;
    dev._protocol = std::make_unique<BufferedProtocol>();
    dev._parser = std::make_unique<XMLParser>(dev._protocol.get(), dev._response);

    REQUIRE(dev.fujicore_set_parser(PARSER::HTML).is_success());
    CHECK(is_parser<HTMLParser>(dev._parser.get()));
    CHECK(dev._parser->outer() == nullptr);

    dev._parser = std::make_unique<NParser>(dev._protocol.get(), dev._response);
    REQUIRE(dev.fujicore_set_parser(PARSER::JSON).is_success());
    CHECK(dev._parser->outer() == nullptr);
}

TEST_CASE("mode NONE after a query is a fresh unchained parser")
{
    QueryValueGuard guard("value");
    TestableNDevice dev;
    dev._protocol = std::make_unique<BufferedProtocol>();
    dev._parser = std::make_unique<XMLParser>(dev._protocol.get(), dev._response);

    REQUIRE(dev.fujicore_set_parser(PARSER::NONE).is_success());
    CHECK(is_parser<NParser>(dev._parser.get()));
    CHECK(dev._parser->outer() == nullptr);
}

TEST_CASE("an invalid mode leaves the parser untouched")
{
    QueryValueGuard guard("value");
    TestableNDevice dev;
    dev._protocol = std::make_unique<BufferedProtocol>();
    dev._parser = std::make_unique<XMLParser>(dev._protocol.get(), dev._response);
    NParser *old = dev._parser.get();

    CHECK(dev.fujicore_set_parser(static_cast<parserMode_t>(99)).is_error());
    CHECK(dev._parser.get() == old);
}

// --------------------------------------------------------------------------------
// Destroying a device whose channel is still open.
// --------------------------------------------------------------------------------

// Notes whether the device still has its buffers, which a real protocol's destructor clears.
class DestructionProtocol : public NetworkProtocol
{
public:
    DestructionProtocol(TestableNDevice &device, bool &hadBuffers)
        : NetworkProtocol(nullptr, nullptr, nullptr), _device(device), _hadBuffers(hadBuffers) {}
    ~DestructionProtocol() override { _hadBuffers = _device.receiveBuffer != nullptr; }
    size_t available() override { return 0; }

private:
    TestableNDevice &_device;
    bool &_hadBuffers;
};

TEST_CASE("a device destroyed with its channel open still has its buffers when the protocol goes")
{
    bool hadBuffers = false;
    {
        TestableNDevice dev;
        dev._protocol = std::make_unique<DestructionProtocol>(dev, hadBuffers);
    }
    CHECK(hadBuffers);
}
