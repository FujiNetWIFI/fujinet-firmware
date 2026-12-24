#include <doctest/doctest.h>

#include <vector>

#include "bus.h"
#include "iec/iecNetwork.h"
#include "NParser.h"

// Built into iec_disk_tests, which provides main() and SYSTEM_BUS.

namespace {

ByteBuffer written;
error_is_true coreResult{false};

class TestNetwork : public iecNetwork
{
public:
    TestNetwork() : iecNetwork(BUS_DEVICEID_NETWORK) {}
    using iecNetwork::fujidev_write;
};

// The bytes the C64 reads back after a WRITE.
std::vector<uint8_t> write_reply(std::optional<ByteBuffer> payload, error_is_true result)
{
    written.clear();
    coreResult = result;

    TestNetwork network;
    FujiIECPacket packet(BUS_DEVICEID_NETWORK, CMD::NET_WRITE, payload);
    network.fujidev_write(packet);

    std::vector<uint8_t> reply;
    while (SYSTEM_BUS.iecCanRead(DEVICE_TALK))
        reply.push_back(SYSTEM_BUS.iecRead());
    return reply;
}

} // namespace

// Link-time stand-ins for NDevice, so the IEC override links without the protocols.
NDevice::NDevice() {}
NDevice::~NDevice() {}
bool NDevice::processCommand(const FUJI_COMMAND_PACKET &) { return false; }
void NDevice::fujidev_read(const FUJI_COMMAND_PACKET &) {}
void NDevice::fujidev_write(const FUJI_COMMAND_PACKET &) {}
void NDevice::fujidev_status(const FUJI_COMMAND_PACKET &) {}
void NDevice::fujidev_set_prefix(const FUJI_COMMAND_PACKET &) {}
void NDevice::fujidev_get_prefix(const FUJI_COMMAND_PACKET &) {}
void NDevice::fujidev_set_query(const FUJI_COMMAND_PACKET &) {}
void NDevice::fujidev_seek(const FUJI_COMMAND_PACKET &) {}
void NDevice::fujidev_tell(const FUJI_COMMAND_PACKET &) {}

error_is_true NDevice::fujicore_write(const ByteBuffer &buf)
{
    written = buf;
    return coreResult;
}

TEST_CASE("a failed network write answers with an error")
{
    auto reply = write_reply(ByteBuffer{'a'}, error_is_true(true));
    REQUIRE(reply.size() == 1);
    CHECK(reply[0] == TRANSACTION_STATUS_ERROR);
}

TEST_CASE("an accepted network write passes every payload byte on")
{
    const ByteBuffer payload{5, 0, 'a'};
    auto reply = write_reply(payload, error_is_true(false));
    CHECK(reply == std::vector<uint8_t>{TRANSACTION_STATUS_OK});
    CHECK(written == payload);
}

TEST_CASE("an accepted network write without a payload answers OK")
{
    auto reply = write_reply(std::nullopt, error_is_true(false));
    CHECK(reply == std::vector<uint8_t>{TRANSACTION_STATUS_OK});
    CHECK(written.empty());
}
