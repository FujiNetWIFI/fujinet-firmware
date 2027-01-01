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

#include "AFPFile.h"

#include <algorithm>
#include <cerrno>
#include <climits>

#include "AFPBridge.h"

namespace
{
int bridge_mode(AFPOpenMode mode)
{
    switch (mode)
    {
    case AFPOpenMode::Write:
        return AFP_BRIDGE_WRITE;
    case AFPOpenMode::Append:
        return AFP_BRIDGE_APPEND;
    case AFPOpenMode::Update:
        return AFP_BRIDGE_UPDATE;
    case AFPOpenMode::Read:
    default:
        return AFP_BRIDGE_READ;
    }
}

std::string leaf(const std::string &path) { return path.substr(path.find_last_of('/') + 1); }

AFPDirEntry dir_entry(const std::string &name, const afp_bridge_info &info)
{
    AFPDirEntry entry;
    entry.name = name;
    entry.is_dir = info.is_dir != 0;
    entry.size = info.size;
    entry.created = info.created;
    entry.modified = info.modified;
    return entry;
}
} // namespace

AFPFile::~AFPFile() { close(); }

struct afp_volume *AFPFile::volume() const
{
    // The library frees every open handle when it unmounts, so a later
    // attachment of the same volume is not this file's.
    if (_attachment == 0 || _session.attachment() != _attachment)
        return nullptr;
    return _session.volume();
}

success_is_true AFPFile::open(const std::string &path, AFPOpenMode mode)
{
    close();
    _error = 0;
    _offset = 0;
    _size = 0;

    struct afp_volume *volume = _session.volume();
    if (volume == nullptr)
    {
        _error = -ENOTCONN;
        RETURN_ERROR_AS_FALSE();
    }

    _error = afp_bridge_open(volume, path.c_str(), bridge_mode(mode), &_file);
    if (_error != 0)
    {
        _file = nullptr;
        RETURN_ERROR_AS_FALSE();
    }

    // The size decides where an append starts, and not every server refuses
    // to open a directory as a file, so an open without both is no use.
    afp_bridge_info info = {};
    int ret = afp_bridge_stat(volume, path.c_str(), &info);
    if (ret == 0 && info.is_dir)
        ret = -EISDIR;
    if (ret != 0)
    {
        afp_bridge_close(volume, path.c_str(), _file);
        _file = nullptr;
        _error = ret;
        RETURN_ERROR_AS_FALSE();
    }

    _path = path;
    _attachment = _session.attachment();
    _size = info.size;
    if (mode == AFPOpenMode::Append)
        _offset = _size;
    RETURN_SUCCESS_AS_TRUE();
}

success_is_true AFPFile::close()
{
    if (_file == nullptr)
        RETURN_SUCCESS_AS_TRUE();

    // Once the library has unmounted the volume it has freed this handle too.
    struct afp_volume *vol = volume();
    _error = vol ? afp_bridge_close(vol, _path.c_str(), _file) : 0;
    _file = nullptr;
    _attachment = 0;
    RETURN_SUCCESS_IF(_error == 0);
}

int AFPFile::read(void *buf, size_t len)
{
    if (_file == nullptr)
        return -EBADF;
    struct afp_volume *vol = volume();
    if (vol == nullptr)
        return -ENOTCONN;
    if (len == 0)
        return 0;
    len = std::min<size_t>(len, INT_MAX);

    int count = afp_bridge_read(vol, _path.c_str(), _file, buf, static_cast<unsigned int>(len),
                                _offset);
    if (count > 0)
        _offset += static_cast<uint64_t>(count);
    return count;
}

int AFPFile::write(const void *buf, size_t len)
{
    if (_file == nullptr)
        return -EBADF;
    struct afp_volume *vol = volume();
    if (vol == nullptr)
        return -ENOTCONN;
    if (len == 0)
        return 0;
    len = std::min<size_t>(len, INT_MAX);

    int count = afp_bridge_write(vol, _path.c_str(), _file, buf,
                                 static_cast<unsigned int>(len), _offset);
    if (count > 0)
    {
        _offset += static_cast<uint64_t>(count);
        _size = std::max(_size, _offset);
    }
    return count;
}

int afp_path_stat(AFPSession &session, const std::string &path, AFPDirEntry &out)
{
    struct afp_volume *volume = session.volume();
    if (volume == nullptr)
        return -ENOTCONN;

    afp_bridge_info info = {};
    int ret = afp_bridge_stat(volume, path.c_str(), &info);
    if (ret != 0)
        return ret;
    out = dir_entry(leaf(path), info);
    return 0;
}

int afp_path_list(AFPSession &session, const std::string &path, std::vector<AFPDirEntry> &out)
{
    out.clear();
    struct afp_volume *volume = session.volume();
    if (volume == nullptr)
        return -ENOTCONN;

    struct afp_file_info *entries = nullptr;
    int ret = afp_bridge_list(volume, path.c_str(), &entries);
    if (ret != 0)
        return ret;

    for (const struct afp_file_info *node = entries; node != nullptr;
         node = afp_bridge_entry_next(node))
    {
        afp_bridge_info info = {};
        afp_bridge_entry_info(node, &info);
        out.push_back(dir_entry(afp_bridge_entry_name(node), info));
    }
    afp_bridge_list_free(entries);
    return 0;
}

int afp_path_remove(AFPSession &session, const std::string &path)
{
    struct afp_volume *volume = session.volume();
    return volume ? afp_bridge_remove(volume, path.c_str()) : -ENOTCONN;
}

int afp_path_rename(AFPSession &session, const std::string &old_path,
                    const std::string &new_path)
{
    struct afp_volume *volume = session.volume();
    return volume ? afp_bridge_rename(volume, old_path.c_str(), new_path.c_str()) : -ENOTCONN;
}

int afp_path_mkdir(AFPSession &session, const std::string &path)
{
    struct afp_volume *volume = session.volume();
    return volume ? afp_bridge_mkdir(volume, path.c_str()) : -ENOTCONN;
}

int afp_path_rmdir(AFPSession &session, const std::string &path)
{
    struct afp_volume *volume = session.volume();
    return volume ? afp_bridge_rmdir(volume, path.c_str()) : -ENOTCONN;
}

int afp_volume_free_space(AFPSession &session, uint64_t &bytes)
{
    struct afp_volume *volume = session.volume();
    if (volume == nullptr)
        return -ENOTCONN;

    unsigned long long count = 0;
    int ret = afp_bridge_free_space(volume, &count);
    if (ret == 0)
        bytes = count;
    return ret;
}
