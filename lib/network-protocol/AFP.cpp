#include "AFP.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>

#include "../../include/debug.h"

#include "AFPPath.h"
#include "status_error_codes.h"

// The part of a URL path below the volume.
static std::string volume_path(const std::string &url_path)
{
    return afp_split_path(url_path).path;
}

NetworkProtocolAFP::NetworkProtocolAFP(std::string *rx_buf, std::string *tx_buf,
                                       std::string *sp_buf, AFPClient &client)
    : NetworkProtocolFS(rx_buf, tx_buf, sp_buf), _session(client)
{
    rename_implemented = true;
    delete_implemented = true;
    mkdir_implemented = true;
    rmdir_implemented = true;
}

fujiError_t NetworkProtocolAFP::report(int afp_error)
{
    _afp_error = afp_error;
    if (afp_error == 0)
        return FUJI_ERROR::NONE;

    fserror_to_error();
    return FUJI_ERROR::UNSPECIFIED;
}

void NetworkProtocolAFP::fserror_to_error()
{
    switch (-_afp_error)
    {
    case 0:
        error = NDEV_STATUS::SUCCESS;
        break;
    case ENOENT:
        error = NDEV_STATUS::FILE_NOT_FOUND;
        break;
    case EEXIST:
        error = NDEV_STATUS::FILE_EXISTS;
        break;
    case EACCES:
    case EPERM:
    case EROFS:
        error = NDEV_STATUS::ACCESS_DENIED;
        break;
    case ENOSPC:
        error = NDEV_STATUS::NO_SPACE_ON_DEVICE;
        break;
    case EISDIR:
    case ENOTDIR:
    case EINVAL:
    case ENAMETOOLONG:
        error = NDEV_STATUS::INVALID_DEVICESPEC;
        break;
    case EHOSTUNREACH:
    case ENETUNREACH:
        error = NDEV_STATUS::NETWORK_UNREACHABLE;
        break;
    case ECONNREFUSED:
        error = NDEV_STATUS::CONNECTION_REFUSED;
        break;
    case ETIMEDOUT:
        error = NDEV_STATUS::SOCKET_TIMEOUT;
        break;
    case ENOTCONN:
        error = NDEV_STATUS::NOT_CONNECTED;
        break;
    default:
        error = NDEV_STATUS::GENERAL;
        break;
    }
}

fujiError_t NetworkProtocolAFP::mount(PeoplesUrlParser *url)
{
    std::string volume = afp_split_path(file_path(url)).volume;

    // AFP://host/*.* and AFP://host/- list the server; neither names a volume.
    if (volume.find_first_of("*?") != std::string::npos || volume == "-")
        volume.clear();

    std::string user = url->user;
    std::string user_password = url->password;
    if (user.empty() && login != nullptr)
    {
        user = *login;
        user_password = password != nullptr ? *password : "";
    }

    int port = url->port.empty() ? 0 : atoi(url->port.c_str());

    if (_session.open(url->host, port, user, user_password, volume).is_error())
        Debug_printf("NetworkProtocolAFP::mount(%s) failed: %d\r\n", url->host.c_str(),
                     _session.error());

    return report(_session.error());
}

fujiError_t NetworkProtocolAFP::umount()
{
    _file.close();
    _session.close();
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolAFP::open_file_handle()
{
    AFPOpenMode mode;

    switch (streamMode)
    {
    case ACCESS_MODE::READ:
        mode = AFPOpenMode::Read;
        break;
    case ACCESS_MODE::WRITE:
        mode = AFPOpenMode::Write;
        break;
    case ACCESS_MODE::APPEND:
        mode = AFPOpenMode::Append;
        break;
    case ACCESS_MODE::READWRITE:
        mode = AFPOpenMode::Update;
        break;
    default:
        return report(-EINVAL);
    }

    _file.open(volume_path(opened_path), mode);
    return report(_file.error());
}

fujiError_t NetworkProtocolAFP::close_file_handle()
{
    _file.close();
    return report(_file.error());
}

fujiError_t NetworkProtocolAFP::read_file_handle(uint8_t *buf, unsigned short len)
{
    // The caller wants exactly len bytes; one read may return fewer.
    for (unsigned short done = 0; done < len;)
    {
        int count = _file.read(buf + done, len - done);
        if (count < 0)
            return report(count);
        if (count == 0)
        {
            error = NDEV_STATUS::END_OF_FILE;
            return FUJI_ERROR::UNSPECIFIED;
        }
        done += count;
    }

    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolAFP::write_file_handle(uint8_t *buf, unsigned short len)
{
    for (unsigned short done = 0; done < len;)
    {
        int count = _file.write(buf + done, len - done);
        if (count < 0)
            return report(count);
        // Nothing written and no error would loop for ever.
        if (count == 0)
            return report(-EIO);
        done += count;
    }

    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolAFP::open_dir_handle()
{
    if (!afp_split_path(dir).volume.empty())
        return report(afp_path_list(_session, volume_path(dir), _entries));

    for (const std::string &name : _session.volume_names())
        _entries.push_back({name, true});
    return report(0);
}

fujiError_t NetworkProtocolAFP::read_dir_entry(char *buf, unsigned short len)
{
    if (_next_entry >= _entries.size())
    {
        error = NDEV_STATUS::END_OF_FILE;
        return FUJI_ERROR::UNSPECIFIED;
    }

    const AFPDirEntry &entry = _entries[_next_entry++];
    snprintf(buf, len, "%s", entry.name.c_str());
    fileSize = static_cast<int>(entry.size);
    is_directory = entry.is_dir;

    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolAFP::close_dir_handle()
{
    _entries = {};
    _next_entry = 0;
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolAFP::stat()
{
    AFPDirEntry entry;
    _afp_error = afp_path_stat(_session, volume_path(opened_path), entry);
    // resolve() probes with this and expects misses, so error is left alone.
    if (_afp_error != 0)
        return FUJI_ERROR::UNSPECIFIED;

    fileSize = static_cast<int>(entry.size);
    return FUJI_ERROR::NONE;
}

off_t NetworkProtocolAFP::seek(off_t position, int whence)
{
    const int64_t size = static_cast<int64_t>(_file.size());
    int64_t offset = static_cast<int64_t>(_file.tell());

    if (whence == SEEK_SET)
        offset = position;
    else if (whence == SEEK_CUR)
        offset += position;
    else if (whence == SEEK_END)
        offset = size - position;

    if (offset < 0)
        offset = 0;

    _file.seek(static_cast<uint64_t>(offset));
    // fileSize counts the bytes that remain.
    fileSize = offset < size ? static_cast<int>(size - offset) : 0;
    receiveBuffer->clear();

    return static_cast<off_t>(offset);
}

template <typename Call>
fujiError_t NetworkProtocolAFP::with_volume(PeoplesUrlParser *url, Call call)
{
    if (mount(url) != FUJI_ERROR::NONE)
        return FUJI_ERROR::UNSPECIFIED;

    fujiError_t outcome = report(call());
    umount();
    return outcome;
}

fujiError_t NetworkProtocolAFP::rename(PeoplesUrlParser *url)
{
    // Splits "dir/OLD,NEW" into filename and destFilename.
    if (NetworkProtocolFS::rename(url) != FUJI_ERROR::NONE)
        return FUJI_ERROR::UNSPECIFIED;

    return with_volume(url, [this] {
        return afp_path_rename(_session, volume_path(filename), volume_path(destFilename));
    });
}

fujiError_t NetworkProtocolAFP::del(PeoplesUrlParser *url)
{
    return with_volume(
        url, [this, url] { return afp_path_remove(_session, volume_path(file_path(url))); });
}

fujiError_t NetworkProtocolAFP::mkdir(PeoplesUrlParser *url)
{
    return with_volume(
        url, [this, url] { return afp_path_mkdir(_session, volume_path(file_path(url))); });
}

fujiError_t NetworkProtocolAFP::rmdir(PeoplesUrlParser *url)
{
    return with_volume(
        url, [this, url] { return afp_path_rmdir(_session, volume_path(file_path(url))); });
}
