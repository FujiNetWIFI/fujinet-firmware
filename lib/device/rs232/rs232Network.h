#ifndef RS232NETWORK_H
#define RS232NETWORK_H

#include "NDevice.h"

class rs232Network : public NDevice
{
protected:
    void rs232_process(const FujiBusPacket &packet) override { NDevice::processCommand(packet); }
    void fujidev_set_query(const FUJI_COMMAND_PACKET &packet) override;
    size_t parser_mode_param(const FUJI_COMMAND_PACKET &packet) const override;
};

#endif /* RS232NETWORK_H */
