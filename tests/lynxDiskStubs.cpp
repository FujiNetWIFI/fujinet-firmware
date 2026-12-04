// Link-time stand-ins for lynx_disk_tests, built against the ComLynx systemBus.
// Transactions are recorded in `bus`, as romMountStubs.cpp records them.

#include "comlynx.h"
#include "BoIPChannel.h"
#include "fujiHost.h"
#include "romMountStubs.h"

#include <cassert>

systemBus SYSTEM_BUS;
BusLog bus;
// bus.outcome holds only the last answer, and an error can be followed by data.
int lynxErrors = 0;

BoIPChannel::BoIPChannel() : _ip(0), _port(0), _listening(false), _local_echo(false),
    _non_blocking(false), _no_delay(false), _fd(-1), _listen_fd(-1), _state(BoIPStopped) {}
BoIPChannel::~BoIPChannel() = default;
void BoIPChannel::updateFIFO() {}
size_t BoIPChannel::dataOut(const void *, size_t) { return 0; }
void BoIPChannel::end() {}
void BoIPChannel::flushOutput() {}

// media.cpp's sibling-file helpers go through the host; these tests never reach them.
const char *fujiHost::get_prefix() { return ""; }
bool fujiHost::file_exists(const char *) { return false; }
fnFile *fujiHost::fnfile_open(const char *, char *, int, const char *) { return nullptr; }
file_size_t fujiHost::file_size(fnFile *) { return file_size_t(-1); }

void virtualDevice::reset() {}
void virtualDevice::comlynx_process(const FujiLynxPacket &) {}

void systemBus::addDevice(virtualDevice *, fujiDeviceID_t) {}
// The asserts are the real bus's, so a transaction it would abort on aborts here.
void systemBus::transaction_accept(transState_t expectMoreData)
{
    assert(_transaction_state == TRANS_STATE::INVALID);
    _transaction_state = expectMoreData;
}

void systemBus::transaction_success()
{
    assert(_transaction_state == TRANS_STATE::NO_GET
           || _transaction_state == TRANS_STATE::DID_GET);
    bus.outcome = Outcome::Success;
    _transaction_state = TRANS_STATE::INVALID;
}

void systemBus::transaction_error()
{
    lynxErrors++;
    bus.outcome = Outcome::Error;
    _transaction_state = TRANS_STATE::INVALID;
}

size_result_t systemBus::transaction_get(void *data, size_t len)
{
    assert(_transaction_state == TRANS_STATE::WILL_GET);
    _transaction_state = TRANS_STATE::DID_GET;
    if (bus.incoming.size() < len)
        RETURN_SIZE_ERROR();
    memcpy(data, bus.incoming.data(), len);
    bus.incoming.erase(bus.incoming.begin(), bus.incoming.begin() + len);
    RETURN_SIZE(len);
}

void systemBus::transaction_send(const void *data, size_t len, bool is_error)
{
    assert(_transaction_state == TRANS_STATE::NO_GET);
    _transaction_state = TRANS_STATE::INVALID;
    bus.outcome = is_error ? Outcome::DataWithError : Outcome::Data;
    bus.answer.assign(static_cast<const uint8_t *>(data),
                      static_cast<const uint8_t *>(data) + len);
}
