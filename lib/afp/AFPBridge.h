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

#ifndef AFP_BRIDGE_H
#define AFP_BRIDGE_H

/* The C face of afpfs-ng for the rest of FujiNet, which never sees the
 * library's own headers. */

#include <time.h>

#ifdef __cplusplus
extern "C"
{
#endif

    struct afp_server;
    struct afp_volume;

    typedef void (*afp_bridge_log_fn)(void *context, const char *message);
    typedef void (*afp_bridge_gone_fn)(void *context, struct afp_volume *volume);

    /* The callbacks and event loop state behind one use of the library. */
    struct afp_bridge;

    /* gone is called whenever a volume is unmounted, including when the server ends the
     * session.  Both get context, and must not call the bridge.  NULL when out of memory. */
    struct afp_bridge *afp_bridge_create(afp_bridge_log_fn log, afp_bridge_gone_fn gone,
                                         void *context);

    /* Starts the library, or does nothing when it runs.  Returns 0, or -1.  The library has
     * room for one bridge in the life of the program, so starting a second one fails.  Calls
     * must not overlap. */
    int afp_bridge_start(struct afp_bridge *bridge);

    /* No callback runs after this returns.  The library itself cannot be stopped. */
    void afp_bridge_destroy(struct afp_bridge *bridge);

    /* The login for this server and user, made if there is not one yet.  NULL on
     * failure, with *error a negative errno; -EACCES is a refused login. */
    struct afp_server *afp_bridge_login(const char *host, int port, const char *user,
                                        const char *password, int *error);

    int afp_bridge_volume_count(struct afp_server *server);
    const char *afp_bridge_volume_name(struct afp_server *server, int index);
    struct afp_volume *afp_bridge_find_volume(struct afp_server *server, const char *name);

    /* Returns 0 on success. */
    int afp_bridge_attach(struct afp_volume *volume);

    /* Unmounts.  The library logs its server out with the last volume. */
    void afp_bridge_detach(struct afp_volume *volume);

    /* Logs out a server that has nothing attached; otherwise does nothing. */
    void afp_bridge_release(struct afp_server *server);

    /* An open file, or one entry of a directory listing. */
    struct afp_file_info;

    enum
    {
        AFP_BRIDGE_READ,   /* must exist */
        AFP_BRIDGE_WRITE,  /* created if missing, truncated if not */
        AFP_BRIDGE_APPEND, /* created if missing */
        AFP_BRIDGE_UPDATE  /* must exist; read and write */
    };

    /* Paths are relative to the volume and start with '/'.  Unless it says
     * otherwise each of these returns 0 or a negative errno. */

    struct afp_bridge_info
    {
        int is_dir;
        unsigned long long size; /* 0 for a directory */
        time_t created;
        time_t modified;
    };

    int afp_bridge_stat(struct afp_volume *volume, const char *path,
                        struct afp_bridge_info *info);

    int afp_bridge_free_space(struct afp_volume *volume, unsigned long long *bytes);

    int afp_bridge_open(struct afp_volume *volume, const char *path, int mode,
                        struct afp_file_info **file);
    int afp_bridge_close(struct afp_volume *volume, const char *path,
                         struct afp_file_info *file);

    /* Bytes transferred, or a negative errno.  A read may be shorter than asked
     * without being at the end; only 0 is end of file. */
    int afp_bridge_read(struct afp_volume *volume, const char *path,
                        struct afp_file_info *file, void *buf, unsigned int len,
                        unsigned long long offset);
    int afp_bridge_write(struct afp_volume *volume, const char *path,
                         struct afp_file_info *file, const void *buf, unsigned int len,
                         unsigned long long offset);

    /* A listing is a chain of entries, freed as a whole. */
    int afp_bridge_list(struct afp_volume *volume, const char *path,
                        struct afp_file_info **entries);
    const char *afp_bridge_entry_name(const struct afp_file_info *entry);
    void afp_bridge_entry_info(const struct afp_file_info *entry,
                               struct afp_bridge_info *info);
    struct afp_file_info *afp_bridge_entry_next(const struct afp_file_info *entry);
    void afp_bridge_list_free(struct afp_file_info *entries);

    int afp_bridge_remove(struct afp_volume *volume, const char *path);
    int afp_bridge_rename(struct afp_volume *volume, const char *old_path,
                          const char *new_path);
    int afp_bridge_mkdir(struct afp_volume *volume, const char *path);
    int afp_bridge_rmdir(struct afp_volume *volume, const char *path);

#ifdef __cplusplus
}
#endif

#endif /* AFP_BRIDGE_H */
