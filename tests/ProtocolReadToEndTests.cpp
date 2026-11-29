#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <deque>

#include "Protocol.h"
#include "TCP.h"
#include "samlib.h"

// TCP.cpp is linked because Protocol.cpp casts to it; it needs the harness peer.
FakePeer fake_peer;

// utils.cpp's speech helper is never called here; the stub keeps SAM out of the link.
int sam(int argc, char **argv) { return 0; }

// Delivers one scripted chunk per status() call; reports connected until the script
// runs out and linkCalls status() calls have passed.
struct ScriptedProtocol : NetworkProtocol
{
    std::string rx, tx, sp;
    std::deque<std::string> script;
    std::string pending;
    size_t linkCalls = 0;
    size_t statusCalls = 0;
    size_t largestRead = 0;
    bool readDelivers = true;

    ScriptedProtocol() : NetworkProtocol(&rx, &tx, &sp) {}

    fujiError_t read(unsigned short len) override
    {
        largestRead = std::max<size_t>(largestRead, len);
        if (!readDelivers)
            return FUJI_ERROR::NONE;
        size_t take = std::min<size_t>(len, pending.size());
        rx += pending.substr(0, take);
        pending.erase(0, take);
        return FUJI_ERROR::NONE;
    }

    fujiError_t status(NetworkStatus *ns) override
    {
        if (!script.empty())
        {
            pending += script.front();
            script.pop_front();
        }
        ns->connected = statusCalls++ < linkCalls;
        return FUJI_ERROR::NONE;
    }

    size_t available() override { return pending.size(); }
};

TEST_CASE("read_to_end drains chunks until the link drops")
{
    ScriptedProtocol proto;
    proto.script = {"one ", "two ", "three"};
    proto.linkCalls = 3;
    CHECK(proto.read_to_end(1000) == "one two three");
}

TEST_CASE("read_to_end keeps reading what is left after the link drops")
{
    ScriptedProtocol proto;
    proto.pending = "tail";
    proto.linkCalls = 0;
    CHECK(proto.read_to_end(1000) == "tail");
}

TEST_CASE("read_to_end truncates at max_bytes")
{
    ScriptedProtocol proto;
    proto.script = {"0123456789", "abcdefghij"};
    proto.linkCalls = 5;
    CHECK(proto.read_to_end(15) == "0123456789abcde");
}

TEST_CASE("read_to_end drains more than 65535 available bytes in chunks")
{
    ScriptedProtocol proto;
    proto.pending.assign(65536 * 2 + 100, 'x');
    proto.linkCalls = 0;
    std::string got = proto.read_to_end(SIZE_MAX);
    CHECK(got.size() == 65536 * 2 + 100);
    CHECK(proto.largestRead <= 32768);
}

TEST_CASE("read_to_end stops when a read delivers nothing")
{
    ScriptedProtocol proto;
    proto.pending = "stuck";
    proto.linkCalls = 1000;
    proto.readDelivers = false;
    CHECK(proto.read_to_end(1000).empty());
}
