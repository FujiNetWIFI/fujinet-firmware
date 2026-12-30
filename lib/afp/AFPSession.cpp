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
#include <mutex>

#include "AFPBridge.h"

AFPSession::~AFPSession() { close(); }

success_is_true AFPSession::open(const std::string &host, int port, const std::string &user,
                                 const std::string &password, const std::string &volume)
{
    close();

    std::lock_guard<std::mutex> guard(_client._open_lock);
    _error = 0;
    _volume_names.clear();

    if (_client.start().is_error())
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
    _attachment = _client.join(found);
    if (_attachment != 0)
    {
        _volume = found;
        RETURN_SUCCESS_AS_TRUE();
    }

    if (afp_bridge_attach(found) != 0)
    {
        afp_bridge_release(server);
        _error = -EACCES;
        RETURN_ERROR_AS_FALSE();
    }

    _attachment = _client.add(found);
    _volume = found;
    RETURN_SUCCESS_AS_TRUE();
}

void AFPSession::close()
{
    if (_volume == nullptr)
        return;

    std::lock_guard<std::mutex> guard(_client._open_lock);
    if (_client.leave(_volume, _attachment))
        afp_bridge_detach(_volume);
    _volume = nullptr;
    _attachment = 0;
}

unsigned AFPSession::attachment() const { return volume() != nullptr ? _attachment : 0; }

struct afp_volume *AFPSession::volume() const
{
    return _client.is_attached(_volume, _attachment) ? _volume : nullptr;
}
