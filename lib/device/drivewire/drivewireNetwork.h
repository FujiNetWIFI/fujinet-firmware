#ifndef DRIVEWIRENETWORK_H
#define DRIVEWIRENETWORK_H

#include "NDevice.h"

class drivewireNetwork : public NDevice
{
protected:
    size_t parser_mode_param(const FUJI_COMMAND_PACKET &packet) const override;
};

#endif /* DRIVEWIRENETWORK_H */
