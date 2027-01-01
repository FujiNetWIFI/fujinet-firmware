#ifndef AFP_FAKE_BRIDGE_H
#define AFP_FAKE_BRIDGE_H

// Stands in for AFPBridge.c, with the library's rules for sharing and ending
// logins and volumes held in memory.  Include it in one file per test.

#include "AFPBridge.h"

#include <climits>
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct FakeNode
{
    bool dir = false;
    std::string data;
    time_t created = 0;
    time_t modified = 0;

    afp_bridge_info info() const { return {dir ? 1 : 0, data.size(), created, modified}; }
};

// An open file, or an entry of a listing.
struct afp_file_info
{
    afp_volume *volume = nullptr;
    std::string path;
    afp_bridge_info info = {};
    int mode = AFP_BRIDGE_READ; // how an open file was opened
    afp_file_info *next = nullptr;
};

struct afp_volume
{
    std::string name;
    afp_server *server = nullptr;
    bool attached = false;
    std::map<std::string, FakeNode> nodes; // by volume-relative path; "/" is implied
    std::vector<std::unique_ptr<afp_file_info>> open_files;
};

struct afp_bridge
{
    afp_bridge_gone_fn gone;
    void *context;
};

struct afp_server
{
    std::string user;
    std::vector<afp_volume> volumes;
    bool logged_in = false;
};

namespace
{
struct Fake
{
    std::map<std::string, afp_server> servers;
    afp_bridge *bridge = nullptr; // the one that was started last
    int starts = 0, logins = 0, attaches = 0, detaches = 0, releases = 0, logouts = 0;
    int opens = 0, closes = 0;
    bool fail_start = false, fail_attach = false;
    bool dirs_open_as_files = false; // some servers let a directory be opened
    int stat_error = 0;              // make every stat fail with this
    size_t max_read = 0;             // cap one read, as a server quantum does
    unsigned int max_write = UINT_MAX; // cap one write; 0 takes nothing
    int login_error = 0;
    int lists = 0;
    std::string last_user, last_password;
    int free_error = 0;
    unsigned long long free_bytes = 0;

    void reset()
    {
        servers.clear();
        starts = logins = attaches = detaches = releases = logouts = 0;
        opens = closes = 0;
        fail_start = fail_attach = false;
        dirs_open_as_files = false;
        stat_error = 0;
        max_read = 0;
        max_write = UINT_MAX;
        login_error = 0;
        lists = 0;
        last_user.clear();
        last_password.clear();
        free_error = 0;
        free_bytes = 0;
    }

    // What the library does once a volume is unmounted.
    void gone(afp_volume *volume) const { bridge->gone(bridge->context, volume); }
} fake;

bool anything_attached(const afp_server &server)
{
    for (const auto &volume : server.volumes)
        if (volume.attached)
            return true;
    return false;
}

std::string parent_of(const std::string &path)
{
    size_t slash = path.find_last_of('/');
    return slash == 0 ? "/" : path.substr(0, slash);
}

std::string leaf_of(const std::string &path)
{
    return path.substr(path.find_last_of('/') + 1);
}

bool is_dir(const afp_volume &volume, const std::string &path)
{
    if (path == "/")
        return true;
    auto found = volume.nodes.find(path);
    return found != volume.nodes.end() && found->second.dir;
}
} // namespace

extern "C"
{

    afp_bridge *afp_bridge_create(afp_bridge_log_fn, afp_bridge_gone_fn gone, void *context)
    {
        return new afp_bridge{gone, context};
    }

    int afp_bridge_start(afp_bridge *bridge)
    {
        fake.starts++;
        fake.bridge = bridge;
        return fake.fail_start ? -1 : 0;
    }

    void afp_bridge_destroy(afp_bridge *bridge) { delete bridge; }

    afp_server *afp_bridge_login(const char *, int, const char *user, const char *password,
                                 int *error)
    {
        fake.logins++;
        fake.last_user = user;
        fake.last_password = password;
        if (fake.login_error)
        {
            *error = fake.login_error;
            return nullptr;
        }
        afp_server &server = fake.servers[user];
        if (server.volumes.empty())
        {
            server.user = user;
            server.volumes.resize(2);
            server.volumes[0].name = "Alpha";
            server.volumes[1].name = "Beta";
            for (auto &volume : server.volumes)
                volume.server = &server;
        }
        server.logged_in = true;
        return &server;
    }

    int afp_bridge_volume_count(afp_server *server)
    {
        return static_cast<int>(server->volumes.size());
    }
    const char *afp_bridge_volume_name(afp_server *server, int index)
    {
        return server->volumes[index].name.c_str();
    }

    afp_volume *afp_bridge_find_volume(afp_server *server, const char *name)
    {
        for (auto &volume : server->volumes)
            if (volume.name == name)
                return &volume;
        return nullptr;
    }

    int afp_bridge_attach(afp_volume *volume)
    {
        fake.attaches++;
        if (fake.fail_attach)
            return -1;
        volume->attached = true;
        return 0;
    }

    void afp_bridge_detach(afp_volume *volume)
    {
        fake.detaches++;
        volume->attached = false;
        volume->open_files.clear();
        if (fake.bridge != nullptr)
            fake.gone(volume);
        if (!anything_attached(*volume->server))
        {
            volume->server->logged_in = false;
            fake.logouts++;
        }
    }

    void afp_bridge_release(afp_server *server)
    {
        fake.releases++;
        if (!anything_attached(*server))
        {
            server->logged_in = false;
            fake.logouts++;
        }
    }

    int afp_bridge_stat(afp_volume *volume, const char *path, afp_bridge_info *info)
    {
        if (fake.stat_error)
            return fake.stat_error;
        if (std::string(path) == "/")
        {
            *info = {1, 0, 0, 0};
            return 0;
        }
        auto found = volume->nodes.find(path);
        if (found == volume->nodes.end())
            return -ENOENT;
        *info = found->second.info();
        return 0;
    }

    int afp_bridge_free_space(afp_volume *, unsigned long long *bytes)
    {
        *bytes = fake.free_bytes;
        return fake.free_error;
    }

    int afp_bridge_open(afp_volume *volume, const char *path, int mode, afp_file_info **file)
    {
        *file = nullptr;
        auto found = volume->nodes.find(path);
        const bool exists = found != volume->nodes.end();
        if (exists && found->second.dir && !fake.dirs_open_as_files)
            return -EISDIR;
        if (!exists)
        {
            if (mode == AFP_BRIDGE_READ || mode == AFP_BRIDGE_UPDATE)
                return -ENOENT;
            if (!is_dir(*volume, parent_of(path)))
                return -ENOENT;
            volume->nodes[path] = FakeNode{};
        }
        else if (mode == AFP_BRIDGE_WRITE)
        {
            found->second.data.clear();
        }
        fake.opens++;
        *file = volume->open_files.emplace_back(new afp_file_info).get();
        (*file)->volume = volume;
        (*file)->path = path;
        (*file)->mode = mode;
        return 0;
    }

    int afp_bridge_close(afp_volume *volume, const char *, afp_file_info *file)
    {
        fake.closes++;
        auto &files = volume->open_files;
        files.erase(std::remove_if(files.begin(), files.end(),
                                   [file](const auto &open) { return open.get() == file; }),
                    files.end());
        return 0;
    }

    int afp_bridge_read(afp_volume *volume, const char *path, afp_file_info *file, void *buf,
                        unsigned int len, unsigned long long offset)
    {
        // A fork opened only for writing cannot be read, as on a real server.
        if (file->mode == AFP_BRIDGE_WRITE || file->mode == AFP_BRIDGE_APPEND)
            return -EACCES;
        const std::string &data = volume->nodes[path].data;
        if (offset >= data.size())
            return 0;
        size_t count = std::min<size_t>(len, data.size() - offset);
        if (fake.max_read)
            count = std::min(count, fake.max_read);
        std::memcpy(buf, data.data() + offset, count);
        return static_cast<int>(count);
    }

    int afp_bridge_write(afp_volume *volume, const char *path, afp_file_info *file,
                         const void *buf, unsigned int len, unsigned long long offset)
    {
        if (file->mode == AFP_BRIDGE_READ)
            return -EACCES;
        len = std::min(len, fake.max_write);
        std::string &data = volume->nodes[path].data;
        if (data.size() < offset + len)
            data.resize(offset + len);
        std::memcpy(&data[offset], buf, len);
        return static_cast<int>(len);
    }

    int afp_bridge_list(afp_volume *volume, const char *path, afp_file_info **entries)
    {
        *entries = nullptr;
        fake.lists++;
        const std::string dir = path;
        if (dir != "/" && volume->nodes.find(dir) == volume->nodes.end())
            return -ENOENT;
        if (!is_dir(*volume, dir))
            return -ENOTDIR;

        afp_file_info *tail = nullptr;
        for (const auto &node : volume->nodes)
        {
            if (parent_of(node.first) != dir)
                continue;
            auto *entry = new afp_file_info;
            entry->path = leaf_of(node.first);
            entry->info = node.second.info();
            if (tail)
                tail->next = entry;
            else
                *entries = entry;
            tail = entry;
        }
        return 0;
    }

    const char *afp_bridge_entry_name(const afp_file_info *entry)
    {
        return entry->path.c_str();
    }
    void afp_bridge_entry_info(const afp_file_info *entry, afp_bridge_info *info)
    {
        *info = entry->info;
    }
    afp_file_info *afp_bridge_entry_next(const afp_file_info *entry) { return entry->next; }

    void afp_bridge_list_free(afp_file_info *entries)
    {
        while (entries)
        {
            afp_file_info *next = entries->next;
            delete entries;
            entries = next;
        }
    }

    int afp_bridge_remove(afp_volume *volume, const char *path)
    {
        auto found = volume->nodes.find(path);
        if (found == volume->nodes.end())
            return -ENOENT;
        if (found->second.dir)
            return -EISDIR;
        volume->nodes.erase(found);
        return 0;
    }

    int afp_bridge_rename(afp_volume *volume, const char *old_path, const char *new_path)
    {
        auto found = volume->nodes.find(old_path);
        if (found == volume->nodes.end())
            return -ENOENT;
        if (volume->nodes.count(new_path))
            return -EEXIST;
        volume->nodes[new_path] = found->second;
        volume->nodes.erase(old_path);
        return 0;
    }

    int afp_bridge_mkdir(afp_volume *volume, const char *path)
    {
        if (volume->nodes.count(path))
            return -EEXIST;
        if (!is_dir(*volume, parent_of(path)))
            return -ENOENT;
        volume->nodes[path].dir = true;
        return 0;
    }

    int afp_bridge_rmdir(afp_volume *volume, const char *path)
    {
        auto found = volume->nodes.find(path);
        if (found == volume->nodes.end())
            return -ENOENT;
        if (!found->second.dir)
            return -ENOTDIR;
        for (const auto &node : volume->nodes)
            if (parent_of(node.first) == path)
                return -ENOTEMPTY;
        volume->nodes.erase(found);
        return 0;
    }

} // extern "C"

#endif /* AFP_FAKE_BRIDGE_H */
