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

#include "AFPSession.h"

#include <cerrno>
#include <map>
#include <mutex>

#include "../../include/debug.h"

#include "AFPBridge.h"

namespace
{
struct Attachment
{
    int holders;
    unsigned id; // tells an attachment apart from a later one at the same address
};

// afpfs-ng keeps one process-wide server list; this table is its owner here.
std::mutex open_lock;     // serialises logins, attaches and detaches
std::mutex attached_lock; // guards the table; never held across a bridge call
std::map<struct afp_volume *, Attachment> attached;
unsigned next_attachment = 1;

void log_line(const char *message) { Debug_printf("AFP: %s\r\n", message); }

// Runs for every unmount, including one the server forced.
void volume_gone(struct afp_volume *volume)
{
    std::lock_guard<std::mutex> guard(attached_lock);
    attached.erase(volume);
}
} // namespace

AFPSession::~AFPSession() { close(); }

success_is_true AFPSession::open(const std::string &host, int port, const std::string &user,
                                 const std::string &password, const std::string &volume)
{
    close();

    std::lock_guard<std::mutex> guard(open_lock);
    _error = 0;
    _volume_names.clear();

    if (afp_bridge_start(log_line, volume_gone) != 0)
    {
        _error = -EIO;
        RETURN_ERROR_AS_FALSE();
    }

    struct afp_server *server =
        afp_bridge_login(host.c_str(), port, user.c_str(), password.c_str(), &_error);
    if (server == nullptr)
        RETURN_ERROR_AS_FALSE();

    for (int idx = 0; idx < afp_bridge_volume_count(server); idx++)
        _volume_names.emplace_back(afp_bridge_volume_name(server, idx));

    if (volume.empty())
    {
        // Nothing holds a login open but an attached volume.
        afp_bridge_release(server);
        RETURN_SUCCESS_AS_TRUE();
    }

    struct afp_volume *found = afp_bridge_find_volume(server, volume.c_str());
    if (found == nullptr)
    {
        afp_bridge_release(server);
        _error = -ENOENT;
        RETURN_ERROR_AS_FALSE();
    }

    // Joining an existing attachment is one step, so an unmount cannot slip in.
    {
        std::lock_guard<std::mutex> table(attached_lock);
        auto entry = attached.find(found);
        if (entry != attached.end())
        {
            entry->second.holders++;
            _attachment = entry->second.id;
            _volume = found;
            RETURN_SUCCESS_AS_TRUE();
        }
    }

    if (afp_bridge_attach(found) != 0)
    {
        afp_bridge_release(server);
        _error = -EACCES;
        RETURN_ERROR_AS_FALSE();
    }

    {
        std::lock_guard<std::mutex> table(attached_lock);
        _attachment = next_attachment++;
        attached[found] = Attachment{1, _attachment};
    }
    _volume = found;
    RETURN_SUCCESS_AS_TRUE();
}

void AFPSession::close()
{
    if (_volume == nullptr)
        return;

    std::lock_guard<std::mutex> guard(open_lock);
    bool last = false;
    {
        std::lock_guard<std::mutex> table(attached_lock);
        auto entry = attached.find(_volume);
        if (entry != attached.end() && entry->second.id == _attachment &&
            --entry->second.holders == 0)
        {
            attached.erase(entry);
            last = true;
        }
    }
    if (last)
        afp_bridge_detach(_volume);
    _volume = nullptr;
    _attachment = 0;
}

unsigned AFPSession::attachment() const { return volume() != nullptr ? _attachment : 0; }

struct afp_volume *AFPSession::volume() const
{
    std::lock_guard<std::mutex> table(attached_lock);
    auto entry = attached.find(_volume);
    if (entry == attached.end() || entry->second.id != _attachment)
        return nullptr;
    return _volume;
}
