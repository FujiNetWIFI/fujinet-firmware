#ifndef RS232NETWORK_H
#define RS232NETWORK_H

#include "NDevice.h"

class rs232Network : public NDevice
{
protected:
    void rs232_process(const FujiBusPacket &packet) override { NDevice::processCommand(packet); }
    void fujidev_set_query(const FUJI_COMMAND_PACKET &packet) override;
    // fujinet-rs232's ISS tracker sends (0, mode), fujinet-lib 4.x (mode, 0).
    size_t parser_mode_param_index(const FUJI_COMMAND_PACKET &packet) const override {
        return packet.paramCount() > 1 && packet.param(0) == 0 ? 1 : 0;
    }
};

#endif /* RS232NETWORK_H */
