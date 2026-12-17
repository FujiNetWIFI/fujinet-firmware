#ifdef BUILD_ADAM

#include "adamNetwork.h"
#include "NParser.h"
#include "debug.h"

#define MAX_ADAM_PACKET_LEN 1024

AdamNetStatus adamNetwork::deviceStatus()
{
    AdamNetStatus status;

    if (_protocol != nullptr && _parser != nullptr)
    {
        // passive: a bus status poll must not trigger deferred protocol
        // work (e.g. the lazy HTTP transaction) inside the reply deadline
        _parser->setFromInterrupt(true);
        NDeviceStatus nstatus = fujicore_status();
        _parser->setFromInterrupt(false);
        statusByte.bits.client_connected = nstatus.conn;
        statusByte.bits.client_data_available = nstatus.avail > 0;
        statusByte.bits.client_error = nstatus.err != NDEV_STATUS::SUCCESS;
    }

    status.length = MAX_ADAM_PACKET_LEN;
    status.devtype = ADAMNET_DEVTYPE::CHAR;
    status.status = statusByte.byte;

    return status;
}

void adamNetwork::fujidev_write(const FUJI_COMMAND_PACKET &packet)
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    if (!packet.data().has_value()
        || fujicore_write(packet.data().value()).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    SYSTEM_BUS.transaction_success();
}

// The program that opened the channel is gone once the Adam reboots
void adamNetwork::adamnet_after_reset()
{
    stop_parser();
    if (_protocol != nullptr)
        _protocol->close();
    _protocol = nullptr;
    _parser = nullptr;
    _response.clear();
    closeFailed = false;
}

void adamNetwork::adamnet_control_receive()
{
    ByteBuffer buf;
    NDeviceStatus nstatus = fujicore_status();
    size_t avail = std::min<size_t>(nstatus.avail, MAX_ADAM_PACKET_LEN);

    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    if (!avail)
    {
        SYSTEM_BUS.transaction_success();
        return;
    }

    if (fujicore_read(buf, avail).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }

    Debug_printf("adamnetNetwork::read len=%d\n", buf.size());
    SYSTEM_BUS.transaction_send(buf);
}

#endif /* BUILD_ADAM */
