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

/* The only file in FujiNet that includes afpfs-ng's headers.  See AFPBridge.h. */

#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "afp.h"
#include "dsi.h"
#include "midlevel.h"

#include "AFPBridge.h"

static afp_bridge_log_fn log_sink;
static afp_bridge_gone_fn gone_sink;

static pthread_mutex_t start_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t loop_cond = PTHREAD_COND_INITIALIZER;
static int loop_running;
static int loop_created;

static void on_log(void *priv, enum loglevels level, int type, const char *message)
{
    (void)priv;
    (void)level;
    (void)type;
    if (log_sink)
        log_sink(message);
}

static int on_unmount(struct afp_volume *volume)
{
    if (gone_sink)
        gone_sink(volume);
    return 0;
}

static void on_loop_started(void)
{
    pthread_mutex_lock(&start_lock);
    loop_running = 1;
    pthread_cond_broadcast(&loop_cond);
    pthread_mutex_unlock(&start_lock);
}

static struct libafpclient client = {
    .unmount_volume = on_unmount,
    .log_for_client = on_log,
    .forced_ending_hook = NULL,
    .scan_extra_fds = NULL,
    .loop_started = on_loop_started,
};

int afp_bridge_start(afp_bridge_log_fn log, afp_bridge_gone_fn gone)
{
    struct timespec deadline;
    int ret;

    pthread_mutex_lock(&start_lock);
    if (!log_sink)
    {
        log_sink = log;
        gone_sink = gone;
        /* The library logs through this table from its first call on. */
        libafpclient_register(&client);
        init_uams();
    }
    /* A loop that could not be created is tried again on the next call. */
    if (!loop_created)
        loop_created = (afp_main_quick_startup(NULL) == 0);

    if (loop_created)
    {
        /* The loop clears its descriptor set as it starts, so nothing
         * may connect until it has been round once. */
        clock_gettime(CLOCK_REALTIME, &deadline);
        deadline.tv_sec += 5;
        while (!loop_running)
            if (pthread_cond_timedwait(&loop_cond, &start_lock, &deadline) != 0)
                break;
    }
    ret = loop_running ? 0 : -1;
    pthread_mutex_unlock(&start_lock);
    return ret;
}

struct afp_server *afp_bridge_login(const char *host, int port, const char *user,
                                    const char *password, int *error)
{
    struct afp_connection_request req;
    struct afp_server *server;

    memset(&req, 0, sizeof(req));
    afp_default_url(&req.url);
    req.uam_mask = default_uams_mask();
    if (port > 0)
        req.url.port = port;

    if ((strlen(host) >= sizeof(req.url.servername)) ||
        (strlen(user) >= sizeof(req.url.username)) ||
        (strlen(password) >= sizeof(req.url.password)))
    {
        *error = -ENAMETOOLONG;
        return NULL;
    }
    snprintf(req.url.servername, sizeof(req.url.servername), "%s", host);
    snprintf(req.url.username, sizeof(req.url.username), "%s", user);
    snprintf(req.url.password, sizeof(req.url.password), "%s", password);

    errno = 0;
    server = afp_server_full_connect(NULL, &req);
    if (server == NULL)
    {
        /* The library leaves the cause in errno. */
        *error = errno ? -errno : -EACCES;
        return NULL;
    }

    /* An existing login is found by server and user alone, so the
     * password has to be checked against the one it was made with. */
    if (strcmp(server->password, password) != 0)
    {
        *error = -EACCES;
        return NULL;
    }
    return server;
}

int afp_bridge_volume_count(struct afp_server *server) { return server->num_volumes; }

const char *afp_bridge_volume_name(struct afp_server *server, int index)
{
    return server->volumes[index].volume_name_printable;
}

struct afp_volume *afp_bridge_find_volume(struct afp_server *server, const char *name)
{
    return find_volume_by_name(server, name);
}

int afp_bridge_attach(struct afp_volume *volume)
{
    char mesg[256];
    unsigned int len = 0;

    mesg[0] = '\0';
    if (afp_connect_volume(volume, volume->server, mesg, &len, sizeof(mesg)))
    {
        if (len && log_sink)
            log_sink(mesg);
        return -1;
    }
    return 0;
}

void afp_bridge_detach(struct afp_volume *volume) { afp_unmount_volume(volume); }

void afp_bridge_release(struct afp_server *server)
{
    if (!server_still_valid(server))
        return;
    if (something_is_mounted(server))
        return;
    afp_logout(server, DSI_DONT_WAIT);
    afp_server_remove(server);
}

/* The library returns failures with either sign. */
static int negative(int ret) { return (ret > 0) ? -ret : ret; }

/* The library copies paths into fixed buffers without checking them. */
static int check_path(const char *path)
{
    if ((path == NULL) || (path[0] != '/'))
        return -EINVAL;
    if (strlen(path) >= AFP_MAX_PATH)
        return -ENAMETOOLONG;
    return 0;
}

/* off_t is 32 bits on some targets; a wrapped offset would hit the wrong
 * part of the file. */
static int check_range(unsigned long long offset, unsigned int len)
{
    off_t start = (off_t)offset;
    off_t end = (off_t)(offset + len);

    if (((unsigned long long)start != offset) || (start < 0) || (end < start))
        return -EFBIG;
    return 0;
}

int afp_bridge_stat(struct afp_volume *volume, const char *path, int *is_dir,
                    unsigned long long *size)
{
    struct stat info;
    int ret;

    if ((ret = check_path(path)) != 0)
        return ret;
    memset(&info, 0, sizeof(info));
    if ((ret = ml_getattr(volume, path, &info)) != 0)
        return negative(ret);
    *is_dir = S_ISDIR(info.st_mode) ? 1 : 0;
    /* The library invents a size for directories; a listing gives 0. */
    *size = *is_dir ? 0 : (unsigned long long)info.st_size;
    return 0;
}

int afp_bridge_open(struct afp_volume *volume, const char *path, int mode,
                    struct afp_file_info **file)
{
    int flags, ret;

    *file = NULL;
    if ((ret = check_path(path)) != 0)
        return ret;
    switch (mode)
    {
    case AFP_BRIDGE_READ:
        flags = O_RDONLY;
        break;
    case AFP_BRIDGE_WRITE:
        flags = O_WRONLY | O_TRUNC;
        break;
    case AFP_BRIDGE_APPEND:
        flags = O_WRONLY;
        break;
    case AFP_BRIDGE_UPDATE:
        flags = O_RDWR;
        break;
    default:
        return -EINVAL;
    }

    /* ml_open() does not create. */
    if ((mode == AFP_BRIDGE_WRITE) || (mode == AFP_BRIDGE_APPEND))
    {
        ret = negative(ml_creat(volume, path, 0644));
        if ((ret != 0) && (ret != -EEXIST))
            return ret;
    }

    if ((ret = ml_open(volume, path, flags, file)) != 0)
    {
        *file = NULL;
        return negative(ret);
    }
    return 0;
}

int afp_bridge_close(struct afp_volume *volume, const char *path, struct afp_file_info *file)
{
    int ret = ml_close(volume, path, file);

    /* On failure the library still has it in the volume's open list and
     * frees it at unmount. */
    if (ret == 0)
        free(file);
    return negative(ret);
}

int afp_bridge_read(struct afp_volume *volume, const char *path, struct afp_file_info *file,
                    void *buf, unsigned int len, unsigned long long offset)
{
    int eof = 0;
    int ret;

    if ((ret = check_path(path)) != 0)
        return ret;
    if ((ret = check_range(offset, len)) != 0)
        return ret;
    ret = ml_read(volume, path, (char *)buf, len, (off_t)offset, file, &eof);
    /* Nothing read without reaching the end is a request that was never
     * answered, and must not pass for the end of the file. */
    if ((ret == 0) && (len > 0) && !eof)
        return -EIO;
    return ret;
}

int afp_bridge_write(struct afp_volume *volume, const char *path, struct afp_file_info *file,
                     const void *buf, unsigned int len, unsigned long long offset)
{
    int ret;

    if ((ret = check_path(path)) != 0)
        return ret;
    if ((ret = check_range(offset, len)) != 0)
        return ret;
    return ml_write(volume, path, (const char *)buf, len, (off_t)offset, file, 0, 0);
}

int afp_bridge_list(struct afp_volume *volume, const char *path,
                    struct afp_file_info **entries)
{
    int is_dir = 0;
    unsigned long long size = 0;
    int ret;

    *entries = NULL;
    /* ml_readdir() gives an empty listing for a path that is not there. */
    if ((ret = afp_bridge_stat(volume, path, &is_dir, &size)) != 0)
        return ret;
    if (!is_dir)
        return -ENOTDIR;

    if ((ret = ml_readdir(volume, path, entries)) != 0)
    {
        afp_ml_filebase_free(entries);
        return negative(ret);
    }
    return 0;
}

const char *afp_bridge_entry_name(const struct afp_file_info *entry) { return entry->name; }

int afp_bridge_entry_is_dir(const struct afp_file_info *entry) { return entry->isdir ? 1 : 0; }

unsigned long long afp_bridge_entry_size(const struct afp_file_info *entry)
{
    return entry->size;
}

struct afp_file_info *afp_bridge_entry_next(const struct afp_file_info *entry)
{
    return entry->next;
}

void afp_bridge_list_free(struct afp_file_info *entries) { afp_ml_filebase_free(&entries); }

int afp_bridge_remove(struct afp_volume *volume, const char *path)
{
    int ret = check_path(path);

    return ret ? ret : negative(ml_unlink(volume, path));
}

int afp_bridge_rename(struct afp_volume *volume, const char *old_path, const char *new_path)
{
    int ret = check_path(old_path);

    if (ret == 0)
        ret = check_path(new_path);
    return ret ? ret : negative(ml_rename(volume, old_path, new_path));
}

int afp_bridge_mkdir(struct afp_volume *volume, const char *path)
{
    int ret = check_path(path);

    return ret ? ret : negative(ml_mkdir(volume, path, 0755));
}

int afp_bridge_rmdir(struct afp_volume *volume, const char *path)
{
    int ret = check_path(path);

    return ret ? ret : negative(ml_rmdir(volume, path));
}
