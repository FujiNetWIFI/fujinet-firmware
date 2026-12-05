#ifdef BUILD_COCO

#include "drivewireNetwork.h"

// fujinet-lib sends the mode in aux1, fujinet-lib-experimental in both.
size_t drivewireNetwork::parser_mode_param(const FUJI_COMMAND_PACKET &) const
{
    return 0;
}

#endif /* BUILD_COCO */
