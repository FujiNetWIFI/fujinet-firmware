#ifdef BUILD_ADAM

#include "adamNetwork.h"
#include "NParser.h"
#include "debug.h"
#include "pinmap.h"

#ifdef FN_ADAM_TCP_WIRE_STATUS
#include "TCP.h"
#endif

#define MAX_ADAM_PACKET_LEN 1024

AdamNetStatus adamNetwork::deviceStatus()
{
    AdamNetStatus status;
    NetworkStatus s;
    status.length = MAX_ADAM_PACKET_LEN;
    status.devtype = ADAMNET_DEVTYPE::CHAR;

#ifdef FN_ADAM_TCP_WIRE_STATUS
    statusByte.byte = 0;
#endif
    if (_protocol != nullptr)
    {
#ifdef FN_ADAM_TCP_WIRE_STATUS
        if (typeid(*_protocol) == typeid(NetworkProtocolTCP))
        {
            const auto pending = static_cast<const NetworkProtocolTCP &>(*_protocol).client_wire_status(s);
            if (pending.has_value())
            {
                statusByte.bits.client_connected = s.connected;
                statusByte.bits.client_data_available = *pending > 0;
                statusByte.bits.client_error = s.error != NDEV_STATUS::SUCCESS;
                status.status = statusByte.byte;
                return status;
            }
        }
#endif
        // passive: a bus status poll must not trigger deferred protocol
        // work (e.g. the lazy HTTP transaction) inside the reply deadline
        _protocol->fromInterrupt = true;
        _protocol->status(&s);
        _protocol->fromInterrupt = false;
        statusByte.bits.client_connected = s.connected == true;
        statusByte.bits.client_data_available = _protocol->available() > 0;
        statusByte.bits.client_error = s.error != NDEV_STATUS::SUCCESS;
    }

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
