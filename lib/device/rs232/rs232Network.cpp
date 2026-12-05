#ifdef BUILD_RS232

#include "rs232Network.h"

// RS232 uses variable length queries
void rs232Network::fujidev_set_query(const FUJI_COMMAND_PACKET &packet)
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);
    if (fujicore_set_query(packet.dataAsString().value_or(""), 0).is_error())
    {
        SYSTEM_BUS.transaction_error();
        return;
    }
    SYSTEM_BUS.transaction_success();
}

// A lone param is the mode; of two, it is aux2, where fujinet-rs232 puts it.
void rs232Network::fujidev_set_parser(const FUJI_COMMAND_PACKET &packet)
{
    SYSTEM_BUS.transaction_accept(TRANS_STATE::NO_GET);

    parserMode_t mode = param_cast<parserMode_t>(packet, packet.paramCount() > 1 ? 1 : 0);

    if (fujicore_set_parser(mode).is_error())
        SYSTEM_BUS.transaction_error();
    else
        SYSTEM_BUS.transaction_success();
}

#endif /* BUILD_RS232 */
