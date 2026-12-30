#ifndef AFP_SERVER_INFO_H
#define AFP_SERVER_INFO_H

#include <cstdint>
#include <cstring>
#include <string>

#include "AFPTestServer.h"

// Where each part of a server's information starts.
struct ServerInfoHeader
{
    u16be_t machine_type;
    u16be_t versions;
    u16be_t login_methods;
    u16be_t icon;
    u16be_t flags;
} __attribute__((packed));

// Follows the name of the server.
struct ServerInfoOffsets
{
    u16be_t signature;
    u16be_t addresses;
    u16be_t directory_names;
    u16be_t long_name;
} __attribute__((packed));

inline void add_pascal(ByteBuffer &data, const std::string &text)
{
    data.push_back(static_cast<uint8_t>(text.size()));
    data.insert(data.end(), text.begin(), text.end());
}

// What a server with one version and one login method tells before a login.
inline ByteBuffer server_info(const std::string &version, const std::string &login_method)
{
    ServerInfoHeader header = {};
    ServerInfoOffsets offsets = {};
    ByteBuffer data(sizeof(header));
    add_pascal(data, "A"); // One letter, as the offsets start at an even address.
    const size_t offsets_at = data.size();
    data.resize(offsets_at + sizeof(offsets));
    header.machine_type = static_cast<uint16_t>(data.size());
    add_pascal(data, "Fake");
    header.versions = static_cast<uint16_t>(data.size());
    data.push_back(1);
    add_pascal(data, version);
    header.login_methods = static_cast<uint16_t>(data.size());
    data.push_back(1);
    add_pascal(data, login_method);
    offsets.signature = static_cast<uint16_t>(data.size());
    data.resize(data.size() + 16);
    std::memcpy(data.data(), &header, sizeof(header));
    std::memcpy(data.data() + offsets_at, &offsets, sizeof(offsets));
    return data;
}

#endif // AFP_SERVER_INFO_H
