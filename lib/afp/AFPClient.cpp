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

#include "AFPClient.h"

#include "../../include/debug.h"

#include "AFPBridge.h"

AFPClient::~AFPClient() { afp_bridge_destroy(_bridge); }

success_is_true AFPClient::start()
{
    if (_bridge == nullptr)
        _bridge = afp_bridge_create(log_line, volume_gone, this);
    if (_bridge == nullptr || afp_bridge_start(_bridge) != 0)
        RETURN_ERROR_AS_FALSE();
    RETURN_SUCCESS_AS_TRUE();
}

unsigned AFPClient::join(struct afp_volume *volume)
{
    std::lock_guard<std::mutex> guard(_attached_lock);
    auto entry = _attached.find(volume);
    if (entry == _attached.end())
        return 0;
    entry->second.holders++;
    return entry->second.id;
}

unsigned AFPClient::add(struct afp_volume *volume)
{
    std::lock_guard<std::mutex> guard(_attached_lock);
    unsigned id = _next_attachment++;
    _attached[volume] = Attachment{1, id};
    return id;
}

bool AFPClient::leave(struct afp_volume *volume, unsigned id)
{
    std::lock_guard<std::mutex> guard(_attached_lock);
    auto entry = _attached.find(volume);
    if (entry == _attached.end() || entry->second.id != id)
        return false;
    if (--entry->second.holders > 0)
        return false;
    _attached.erase(entry);
    return true;
}

bool AFPClient::is_attached(struct afp_volume *volume, unsigned id)
{
    std::lock_guard<std::mutex> guard(_attached_lock);
    auto entry = _attached.find(volume);
    return entry != _attached.end() && entry->second.id == id;
}

void AFPClient::log_line(void *, const char *message) { Debug_printf("AFP: %s\r\n", message); }

// Runs for every unmount, including one the server forced.
void AFPClient::volume_gone(void *context, struct afp_volume *volume)
{
    AFPClient *client = static_cast<AFPClient *>(context);
    std::lock_guard<std::mutex> guard(client->_attached_lock);
    client->_attached.erase(volume);
}
