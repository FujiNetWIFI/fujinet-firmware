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

#ifndef AFP_CLIENT_H
#define AFP_CLIENT_H

#include <map>
#include <mutex>

#include "global_types.h"

struct afp_bridge;
struct afp_volume;

// The AFP library and the volumes attached through it.  The library runs once
// in the life of the program, so whatever starts AFP owns the only client, and
// the client must outlive every session made on it.
class AFPClient
{
public:
    AFPClient() = default;
    ~AFPClient();

    AFPClient(const AFPClient &) = delete;
    AFPClient &operator=(const AFPClient &) = delete;

private:
    friend class AFPSession;

    struct Attachment
    {
        int holders;
        unsigned id; // tells an attachment apart from a later one at the same address
    };

    // Starts the library, or does nothing when it runs.  Needs _open_lock.
    success_is_true start();

    // 0 when the volume is not attached.  Otherwise the id of the attachment,
    // which has one more holder.
    unsigned join(struct afp_volume *volume);
    unsigned add(struct afp_volume *volume);

    // True when that was the final holder, who then has to detach the volume.
    bool leave(struct afp_volume *volume, unsigned id);
    bool is_attached(struct afp_volume *volume, unsigned id);

    static void log_line(void *context, const char *message);
    static void volume_gone(void *context, struct afp_volume *volume);

    std::mutex _open_lock; // serialises logins, attaches and detaches
    struct afp_bridge *_bridge = nullptr;

    std::mutex _attached_lock; // guards what follows; never held across a bridge call
    std::map<struct afp_volume *, Attachment> _attached;
    unsigned _next_attachment = 1;
};

#endif /* AFP_CLIENT_H */
