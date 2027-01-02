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

#ifndef AFP_FILE_H
#define AFP_FILE_H

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <string>
#include <vector>

#include "global_types.h"

#include "AFPSession.h"

struct afp_file_info;

// Paths here are relative to the session's volume and start with '/'.

enum class AFPOpenMode
{
    Read,   // must exist
    Write,  // created if missing, truncated if not
    Append, // created if missing; starts at the end
    Update  // must exist; read and write in place
};

struct AFPDirEntry
{
    std::string name;
    bool is_dir = false;
    uint64_t size = 0;
    time_t created = 0;
    time_t modified = 0;
};

// One open file on a session's volume, with its own position.  The session
// must outlive it, and closing or reopening the session ends the file.
class AFPFile
{
public:
    explicit AFPFile(AFPSession &session) : _session(session) {}
    ~AFPFile();

    AFPFile(const AFPFile &) = delete;
    AFPFile &operator=(const AFPFile &) = delete;

    success_is_true open(const std::string &path, AFPOpenMode mode);
    success_is_true close();

    // Bytes transferred, or a negative errno.  A read may return fewer bytes
    // than asked for without being at the end; only 0 means end of file.
    int read(void *buf, size_t len);
    int write(const void *buf, size_t len);

    void seek(uint64_t offset) { _offset = offset; }
    uint64_t tell() const { return _offset; }
    uint64_t size() const { return _size; }
    bool is_open() const { return _file != nullptr; }

    // 0, or the negative errno of the last failed open or close.
    int error() const { return _error; }

private:
    // The volume, as long as the attachment the file was opened on still stands.
    struct afp_volume *volume() const;

    AFPSession &_session;
    unsigned _attachment = 0;
    struct afp_file_info *_file = nullptr;
    std::string _path;
    uint64_t _offset = 0;
    uint64_t _size = 0;
    int _error = 0;
};

// Each returns 0 or a negative errno; -ENOTCONN when the session has no volume.
int afp_path_stat(AFPSession &session, const std::string &path, AFPDirEntry &out);
int afp_path_list(AFPSession &session, const std::string &path, std::vector<AFPDirEntry> &out);
int afp_path_remove(AFPSession &session, const std::string &path);
int afp_path_rename(AFPSession &session, const std::string &old_path,
                    const std::string &new_path);
int afp_path_mkdir(AFPSession &session, const std::string &path);
int afp_path_rmdir(AFPSession &session, const std::string &path);
int afp_volume_free_space(AFPSession &session, uint64_t &bytes);

#endif /* AFP_FILE_H */
