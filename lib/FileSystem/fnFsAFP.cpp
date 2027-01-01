#include "fnFsAFP.h"

#include <cstdlib>
#include <new>
#include <vector>

#include "../../include/debug.h"

#include "AFPFile.h"
#include "AFPPath.h"
#include "fnFileAFP.h"
#include "peoples_url_parser.h"

FileSystemAFP::FileSystemAFP(AFPClient &client)
    : _session(new(std::nothrow) AFPSession(client))
{
}

success_is_true FileSystemAFP::start(const char *url, const char *user, const char *password)
{
    if (_started || _session == nullptr || url == nullptr || url[0] == '\0')
        RETURN_ERROR_AS_FALSE();

    PeoplesUrlParser parsed(url);
    const AFPPath where = afp_split_path(parsed.path);
    if (parsed.host.empty() || where.volume.empty())
    {
        Debug_printf("FileSystemAFP::start() - \"%s\" names no volume\n", parsed.host.c_str());
        RETURN_ERROR_AS_FALSE();
    }

    std::string login = parsed.user;
    std::string secret = parsed.password;
    if (login.empty() && user != nullptr)
    {
        login = user;
        secret = password != nullptr ? password : "";
    }

    const int port = atoi(parsed.port.c_str()); // 0, the default, when there is none
    if (_session->open(parsed.host, port, login, secret, where.volume).is_error())
    {
        Debug_printf("FileSystemAFP::start() - \"%s\" volume \"%s\" failed: %d\n",
                     parsed.host.c_str(), where.volume.c_str(), _session->error());
        RETURN_ERROR_AS_FALSE();
    }

    _root = where.path == "/" ? "" : where.path;
    _started = true;
    RETURN_SUCCESS_AS_TRUE();
}

bool FileSystemAFP::running() { return _started && _session->volume() != nullptr; }

std::string FileSystemAFP::full_path(const char *path) const
{
    std::string full = _root;
    if (path[0] != '/')
        full += '/';
    full += path;
    while (full.size() > 1 && full.back() == '/')
        full.pop_back();
    return full;
}

void FileSystemAFP::drop_listing()
{
    if (_dircache)
        _dircache->clear();
}

bool FileSystemAFP::exists(const char *path)
{
    AFPDirEntry entry;
    return _started && path != nullptr &&
           afp_path_stat(*_session, full_path(path), entry) == 0;
}

bool FileSystemAFP::is_dir(const char *path)
{
    AFPDirEntry entry;
    return _started && path != nullptr &&
           afp_path_stat(*_session, full_path(path), entry) == 0 && entry.is_dir;
}

success_is_true FileSystemAFP::remove(const char *path)
{
    if (!_started || path == nullptr)
        RETURN_ERROR_AS_FALSE();

    // The other file systems take a file or a directory here.
    if (is_dir(path))
        return rmdir(path);

    drop_listing();
    RETURN_SUCCESS_IF(afp_path_remove(*_session, full_path(path)) == 0);
}

success_is_true FileSystemAFP::rename(const char *path_from, const char *path_to)
{
    if (!_started || path_from == nullptr || path_to == nullptr)
        RETURN_ERROR_AS_FALSE();

    drop_listing();
    RETURN_SUCCESS_IF(afp_path_rename(*_session, full_path(path_from), full_path(path_to)) ==
                      0);
}

success_is_true FileSystemAFP::mkdir(const char *path)
{
    if (!_started || path == nullptr)
        RETURN_ERROR_AS_FALSE();

    drop_listing();
    RETURN_SUCCESS_IF(afp_path_mkdir(*_session, full_path(path)) == 0);
}

success_is_true FileSystemAFP::rmdir(const char *path)
{
    if (!_started || path == nullptr)
        RETURN_ERROR_AS_FALSE();

    drop_listing();
    RETURN_SUCCESS_IF(afp_path_rmdir(*_session, full_path(path)) == 0);
}

FILE *FileSystemAFP::file_open(const char *path, const char *mode)
{
    Debug_println("FileSystemAFP::file_open() - ERROR! Use filehandler_open() instead");
    return nullptr;
}

#ifndef FNIO_IS_STDIO
FileHandler *FileSystemAFP::filehandler_open(const char *path, const char *mode)
{
    if (!_started || path == nullptr)
        return nullptr;

    std::unique_ptr<FileHandlerAFP> handler(new (std::nothrow) FileHandlerAFP(_session));
    if (handler == nullptr || handler->open(full_path(path), mode).is_error())
        return nullptr;

    // A file made by this open is not in the kept listing.
    if (mode[0] != 'r')
        drop_listing();

    return handler.release();
}
#endif

success_is_true FileSystemAFP::fill_dircache(const char *path)
{
    std::vector<AFPDirEntry> entries;
    if (afp_path_list(*_session, full_path(path), entries) != 0)
        RETURN_ERROR_AS_FALSE();

    for (const AFPDirEntry &entry : entries)
    {
        if (entry.name.empty() || entry.name[0] == '.')
            continue;

        // lib/afp does not report when a file was changed.
        const auto size = static_cast<uint32_t>(entry.size);
        if (_dircache->add_entry(entry.name.c_str(), entry.is_dir, size, 0).is_error())
            RETURN_ERROR_AS_FALSE();
    }

    RETURN_SUCCESS_AS_TRUE();
}
