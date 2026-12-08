#ifndef ROMMOUNTSTUBS_H
#define ROMMOUNTSTUBS_H

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

#include "bus.h"
#include "hostStubs.h"

enum class Reply { Ack, Nak, None };

struct Sent
{
    fujiDeviceID_t device;
    fujiCommandID_t command;
    std::vector<uint32_t> params;
    std::string payload;
};

// How a device last ended a transaction with the computer.
enum class Outcome { None, Success, Error, Data, DataWithError };

// FujiBus packets the systemBus stub was given, and the replies it plays back.
// Also how the device answered the computer through the transaction calls.
struct BusLog
{
    std::vector<Sent> sent;
    std::vector<Reply> replies; // one per packet; ACK once it runs out

    Outcome outcome = Outcome::None;
    std::vector<uint8_t> answer;   // what transaction_send() sent
    std::vector<uint8_t> incoming; // what transaction_get() hands the device

    void reset()
    {
        sent.clear();
        replies.clear();
        outcome = Outcome::None;
        answer.clear();
        incoming.clear();
    }
};

extern BusLog bus;

// What msx_rom_db_open() serves; no database at all when hasDb is false.
struct MsxRomDb
{
    bool hasDb = false;
    std::string text;

    void reset()
    {
        hasDb = false;
        text.clear();
    }
};

extern MsxRomDb msx_rom_db;

#endif // ROMMOUNTSTUBS_H
