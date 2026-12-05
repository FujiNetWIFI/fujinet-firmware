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
size_t rs232Network::parser_mode_param(const FUJI_COMMAND_PACKET &packet) const
{
    return packet.paramCount() > 1 ? 1 : 0;
}

#endif /* BUILD_RS232 */
