// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2020 James Johnston
//
// Meatloaf is free software : you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// Meatloaf is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with Meatloaf. If not, see <http://www.gnu.org/licenses/>.

#ifndef IEC_H
#define IEC_H

#include "bus.h"
#include "IECBusHandler.h"
#include "FujiIECPacket.h"
#include "virtualDevice.h"
#include "IECFileDevice.h"
#include "string_utils.h"
#include "NetIEC.h"
#include "BoIPChannel.h"

#define FUJI_COMMAND_PACKET FujiIECPacket

#define BUS_DEVICEID_PRINTER 4
#define BUS_DEVICEID_DISK 8
#define BUS_DEVICEID_NETWORK 16

enum {
  OPCODE_NO_PAYLOAD  = 0x01,
  OPCODE_HAS_PAYLOAD = 0x02,
};

// First byte of every command response, followed by any reply data
enum {
  TRANSACTION_STATUS_OK    = 0x00,
  TRANSACTION_STATUS_ERROR = 0x01,
};

// The class FujiDiskDrive derives from on this bus
using DiskDriveBase = IECFileDevice;
class DiskMedia;
using DiskDriveMedia = DiskMedia;
class iecDrive;
using PlatformDiskDrive = iecDrive;

class iecFuji;
class FujiDiskDrive;

/**
 * @class systemBus
 * @brief the system bus that all virtualDevices attach to.
 */
class systemBus : public IECBusHandler, public SystemBusBase
{
public:
    systemBus();

    /**
     * @brief called in main.cpp to set up the bus.
     */
    void setup();

    /**
     * @brief Run one iteration of the bus service loop
     */
    void service();

    /**
     * @brief called from main shutdown to clean up the device.
     */
    void shutdown();

    // needed for fujiDevice compatibility
    void changeDeviceId(iecDrive *pDevice, int device_id);

    CHARSET busCharset() const override { return CHARSET::PETSCII; }

    void transaction_accept(transState_t expectMoreData) override;
    void transaction_success() override;
    void transaction_error() override;
    using SystemBusBase::transaction_get;
    size_result_t transaction_get(void *data, size_t len) override;
    using SystemBusBase::transaction_send;
    void transaction_send(const void *data, size_t len, bool is_error=false) override;

    // FIXME - bus should be creating the packet
    FujiIECPacket *_activePacket {};

    // FIXME - belongs in IECBusHandler, not here or in devices
    int8_t iecCanRead(device_state_t state) {
        if (state == DEVICE_TALK)
            return std::min((size_t) 2, _transaction_response.size());
        return 0;
    }
    uint8_t iecRead() {
        uint8_t val = 0;
        if (_transaction_response.size())
        {
            val = _transaction_response.front();
            _transaction_response.erase(_transaction_response.begin());
        }
        return val;
    }

    void rotateDevices(const std::vector<FujiDiskDrive *> &devices, int amount) {}
    fujiDeviceID_t fujiIDForDevice(FujiDiskDrive *device);

 private:
    ByteBuffer _transaction_response;

    // With [BOIP] enabled, an emulator's bus master sends the transactions over NetIEC
    BoIPChannel _boip;
    NetIEC _netiec{*this};

};
/**
 * @brief Return
 */
extern systemBus SYSTEM_BUS;

#endif /* IEC_H */
