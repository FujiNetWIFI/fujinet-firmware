#ifdef BUILD_IEC

#include "iecNetwork.h"

void iecNetwork::fujidev_write(const FUJI_COMMAND_PACKET &packet)
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);
    NDevice::fujicore_write(packet.data().value_or(ByteBuffer{}));
    SYSTEM_BUS.transaction_success();
}

// The mode byte may come alone; fujinet-lib 5.x sends it twice.
void iecNetwork::fujidev_set_parser(const FUJI_COMMAND_PACKET &packet)
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    parserMode_t mode = param_cast<parserMode_t>(packet, 0);

    if (fujicore_set_parser(mode).is_error())
        SYSTEM_BUS.transaction_error();
    else
        SYSTEM_BUS.transaction_success();
}

#endif /* BUILD_IEC */
