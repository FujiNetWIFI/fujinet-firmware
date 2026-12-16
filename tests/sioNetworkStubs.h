#ifndef SIONETWORK_STUBS_H
#define SIONETWORK_STUBS_H

#include <optional>
#include <string>

// What the systemBus stubs in sioNetworkStubs.cpp were told to answer.
struct BusLog
{
    int success = 0;
    int error = 0;
    std::string sent;
    bool sent_error = false;
    // What transaction_get() hands over; unset, it fails.
    std::optional<std::string> incoming;
};

extern BusLog bus;

// The line ending the last FNJSON, FNHTML or FNXML was given.
extern std::string parser_eol;

// What every FNJSON, FNHTML and FNXML reports as its last query's value.
extern std::optional<std::string> parser_raw_value;

#endif // SIONETWORK_STUBS_H
