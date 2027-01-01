#ifndef AFP_NETWORK_UNIT_H
#define AFP_NETWORK_UNIT_H

// One N: unit speaking AFP, driven the way the device drives it.  Include it in
// one file per test: it defines the stubs that Protocol.cpp and utils.cpp need.

#include "AFP.h"
#include "fnTcpClient.h"
#include "samlib.h"
#include "utils.h"

#include <algorithm>
#include <memory>
#include <string>

FakePeer fake_peer;
int sam(int, char **) { return 0; }

struct AFPNetworkUnit
{
    std::string rx_data, tx_data, sp_data;
    std::string user, password;
    NetworkProtocolAFP protocol;
    std::unique_ptr<PeoplesUrlParser> url;

    AFPNetworkUnit(AFPClient &client, const std::string &login_user,
                   const std::string &login_password)
        : user(login_user), password(login_password),
          protocol(&rx_data, &tx_data, &sp_data, client)
    {
        protocol.login = &user;
        protocol.password = &password;
    }

    PeoplesUrlParser *parse(const std::string &address)
    {
        url = std::make_unique<PeoplesUrlParser>(address);
        return url.get();
    }

    fujiError_t open(const std::string &address, fileAccessMode_t mode)
    {
        return protocol.open(parse(address), mode, NETPROTO_TRANS::NONE);
    }

    fujiError_t write(const std::string &data)
    {
        tx_data = data;
        return protocol.write(data.size());
    }

    // Reads in pieces of at most chunk bytes until there is no more.
    std::string read_all(size_t chunk)
    {
        std::string out;
        for (;;)
        {
            size_t want = std::min<size_t>(chunk, protocol.available());
            if (want == 0 || protocol.read(want) != FUJI_ERROR::NONE)
                return out;
            out += rx_data;
            rx_data.clear();
        }
    }

    // "<error>" when the file does not open.
    std::string contents(const std::string &address)
    {
        if (open(address, ACCESS_MODE::READ) != FUJI_ERROR::NONE)
            return "<error>";
        std::string out = read_all(256);
        protocol.close();
        return out;
    }

    // Each name between newlines, a directory with a '/' after it.
    std::string list(const std::string &address)
    {
        const auto raw = static_cast<netProtoTranslation_t>(DIR_FORMAT::RAW);
        if (protocol.open(parse(address), ACCESS_MODE::DIRECTORY, raw) != FUJI_ERROR::NONE)
            return "<error>";
        std::string out = "\n" + read_all(256);
        protocol.close();
        // The line ending depends on the platform the test is built for.
        out.erase(std::remove(out.begin(), out.end(), '\r'), out.end());
        std::replace(out.begin(), out.end(), '\x9b', '\n');
        return out;
    }
};

#endif /* AFP_NETWORK_UNIT_H */
