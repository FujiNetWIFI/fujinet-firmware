// Meatloaf - A Commodore 64/128 multi-device emulator
// https://github.com/idolpx/meatloaf
// Copyright(C) 2026 James Johnston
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

#ifndef AFP_SESSION_H
#define AFP_SESSION_H

#include <string>
#include <vector>

#include "global_types.h"

#include "AFPClient.h"

struct afp_volume;

// One user's hold on one AFP volume.  Logins and attachments are shared
// between the sessions of a client and last until the final holder closes.
class AFPSession
{
public:
    explicit AFPSession(AFPClient &client) : _client(client) {}
    ~AFPSession();

    AFPSession(const AFPSession &) = delete;
    AFPSession &operator=(const AFPSession &) = delete;

    // port 0 is the default.  An empty volume lists the names and attaches nothing.
    success_is_true open(const std::string &host, int port, const std::string &user,
                         const std::string &password, const std::string &volume);

    void close();

    // nullptr when nothing is attached, or once the library has unmounted it.
    // Nothing protects a call already using the pointer when that happens.
    struct afp_volume *volume() const;

    // Identifies this attachment while it lasts; 0 when there is none.  A
    // session that is reopened gets a different one.
    unsigned attachment() const;

    const std::vector<std::string> &volume_names() const { return _volume_names; }

    // 0, or the negative errno of the last failed open.
    int error() const { return _error; }

private:
    AFPClient &_client;
    struct afp_volume *_volume = nullptr;
    unsigned _attachment = 0;
    std::vector<std::string> _volume_names;
    int _error = 0;
};

#endif /* AFP_SESSION_H */
