
#include "fnFsFTP.h"

#include <new>

#include "compat_string.h"

#include "../../include/debug.h"

#ifdef ESP_PLATFORM
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#endif

#include "fnSystem.h"
#include "fnFileCache.h"
#include "fnFileFTP.h"

#define COPY_BLK_SIZE 4096

// Smaller files are quick to download, and then need no new transfer per seek
#define FTP_STREAM_MIN_SIZE 204800

FileSystemFTP::FileSystemFTP()
{
    Debug_printf("FileSystemFTP::ctor\n");
    _ftp = nullptr;
    _url = nullptr;
}

FileSystemFTP::~FileSystemFTP()
{
    Debug_printf("FileSystemFTP::dtor\n");
    if (_started)
    {
        _ftp->logout();
    }
    if (_ftp != nullptr)
        delete _ftp;
}

success_is_true FileSystemFTP::start(const char *url, const char *user, const char *password)
{
    fujiError_t res;

    if (_started)
        RETURN_ERROR_AS_FALSE();

    if(url == nullptr || url[0] == '\0')
        RETURN_ERROR_AS_FALSE();

    if (_ftp != nullptr)
        delete _ftp;

    _ftp = new fnFTP();
    if (_ftp == nullptr)
    {
        Debug_printf("FileSystemFTP::start() - failed to create FTP client\n");
        RETURN_ERROR_AS_FALSE();
    }

    _url = std::make_unique<PeoplesUrlParser>(url);
    if (!_url->isValidUrl())
    {
        Debug_printf("FileSystemFTP::start() - failed to parse URL \"%s\"\n", url);
        RETURN_ERROR_AS_FALSE();
    }

    _ftp->set_security(*_url);

    // Store credentials for reconnection
    _username = (user == nullptr ? "anonymous" : user);
    _password = (password == nullptr ? "fujinet@fujinet.online" : password);

    res = _ftp->login(
        _username.c_str(),
        _password.c_str(),
        _url->host,
        _url->port.empty() ? 21 : atoi(_url->port.c_str())
    );

    if (res != FUJI_ERROR::NONE)
    {
        Debug_printf("FileSystemFTP::start() - FTP login failed: %s\n", _url->host.c_str());
        RETURN_ERROR_AS_FALSE();
        }

    Debug_printf("FTP logged in: %s\n", _url->host.c_str());

    _started = true;

    RETURN_SUCCESS_AS_TRUE();
}

bool FileSystemFTP::exists(const char *path)
{
    if (ensure_connected().is_error() || path == nullptr)
        return false;
    // TODO
    Debug_printf("FileSystemFTP::exists(\"%s\")\n", path);

    // Use LIST to check if path exists (works for both files and directories)
    fujiError_t res = _ftp->open_directory(path, "");

    if (res != FUJI_ERROR::NONE)  // open_directory returns FUJI_ERROR::NONE on success
    {
        Debug_printf("Path does not exist\n");
        return false;
    }

    // Read at least one entry to confirm it exists
    string filename;
    long filesz;
    bool is_directory;

    res = _ftp->read_directory(filename, filesz, is_directory);
    bool exists = (res == FUJI_ERROR::NONE && !filename.empty());

    Debug_printf("Path %s\n", exists ? "exists" : "does not exist");
    return exists;
}

success_is_true FileSystemFTP::remove(const char *path)
{
    if (!_started || path == nullptr)
        RETURN_ERROR_AS_FALSE();

    Debug_printf("FileSystemFTP::remove(\"%s\")\n", path);

    // Attempt to delete the file
    if (_ftp->delete_file(path) == FUJI_ERROR::NONE)
    {
        Debug_printf("File deleted successfully\n");
        RETURN_SUCCESS_AS_TRUE();
    }

    Debug_printf("Failed to delete file\n");
    RETURN_ERROR_AS_FALSE();
}

success_is_true FileSystemFTP::rename(const char *pathFrom, const char *pathTo)
{
    if (!_started || pathFrom == nullptr || pathTo == nullptr)
        RETURN_ERROR_AS_FALSE();

    Debug_printf("FileSystemFTP::rename(\"%s\" -> \"%s\")\n", pathFrom, pathTo);

    // Attempt to rename the file
    if (_ftp->rename_file(pathFrom, pathTo) == FUJI_ERROR::NONE)
    {
        Debug_printf("File renamed successfully\n");
        RETURN_SUCCESS_AS_TRUE();
    }

    Debug_printf("Failed to rename file\n");
    RETURN_ERROR_AS_FALSE();
}

FILE  *FileSystemFTP::file_open(const char *path, const char *mode)
{
    Debug_printf("FileSystemFTP::file_open() - ERROR! Use filehandler_open() instead\n");
    return nullptr;
}

#ifndef FNIO_IS_STDIO
FileHandler *FileSystemFTP::filehandler_open(const char *path, const char *mode)
{
    if (mode != nullptr && mode[0] == 'r' && strchr(mode, '+') == nullptr)
    {
        FileHandler *fh = FileCache::open(_url->getFullURL().c_str(), path, mode);
        if (fh == nullptr)
            fh = stream_file(path);
        if (fh != nullptr)
            return fh;
    }
    if (mode != nullptr && mode[0] == 'w' && strchr(mode, '+') == nullptr)
        return upload_file(path);
    return cache_file(path, mode);
}

std::unique_ptr<fnFTP> FileSystemFTP::second_login()
{
    std::unique_ptr<fnFTP> ftp(new (std::nothrow) fnFTP());
    if (ftp == nullptr)
        return nullptr;

    ftp->set_security(*_url);
    if (ftp->login(_username, _password, _url->host,
                   _url->port.empty() ? 21 : atoi(_url->port.c_str())) != FUJI_ERROR::NONE)
    {
        Debug_println("FileSystemFTP::second_login - refused");
        return nullptr;
    }
    return ftp;
}

FileHandler *FileSystemFTP::stream_file(const char *path)
{
    if (ensure_connected().is_error())
        return nullptr;

    int32_t size = _ftp->get_file_size(path);
    // 421: the server ended the idle connection
    if (size < 0 && _ftp->status() == 421 && _ftp->reconnect() == FUJI_ERROR::NONE)
        size = _ftp->get_file_size(path);
    if (size < FTP_STREAM_MIN_SIZE)
        return nullptr;

    return FileHandlerFTP::create(second_login(), path, size);
}

FileHandler *FileSystemFTP::upload_file(const char *path)
{
    if (ensure_connected().is_error() || path == nullptr)
        return nullptr;

    FileHandler *fh = FileHandlerFTPUpload::create(second_login(), path);
    if (fh == nullptr)
        return nullptr;

    // The server has emptied the old file, so what was kept of it is out of date
    FileCache::discard(_url->getFullURL().c_str(), path);
    if (_dircache)
        _dircache->clear();
    return fh;
}

// Read file from FTP path and write it to cache file
// Return FileHandler* on success (memory or SD file), nullptr on error
FileHandler *FileSystemFTP::cache_file(const char *path, const char *mode)
{
    Debug_printf("FileSystemFTP::cache_file(\"%s\", \"%s\")\n", path, mode);

    // Try SD cache first
    FileHandler *fh = FileCache::open(_url->getFullURL().c_str(), path, mode);
    if (fh != nullptr)
        return fh; // cache hit, done

    // Create new cache file (starts in memory)
    fc_handle *fc = FileCache::create(_url->getFullURL().c_str(), path);
    if (fc == nullptr)
        return nullptr;

    // Get file size from FTP server
    int32_t filesize = _ftp->get_file_size(path);
    Debug_printf("File size reported by server: %lu bytes\n", filesize);

    // Open FTP file
    Debug_println("Initiating file RETR");
    if (_ftp->open_file(path, false) != FUJI_ERROR::NONE)
    {
        Debug_println("FileSystemFTP::cache_file - RETR failed");
        return nullptr;
    }

    // Retrieve FTP data
    bool cancel = false;
    int available;

    // Allocate copy buffer
    // uint8_t *buf = (uint8_t *)heap_caps_malloc(COPY_BLK_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *buf = (uint8_t *)malloc(COPY_BLK_SIZE);
    if (buf == nullptr)
    {
        Debug_println("FileSystemFTP::cache_file - failed to allocate buffer");
        return nullptr;
    }

    Debug_println("Retrieving file data");
    while ( !cancel )
    {
        available = _ftp->data_available();

        if (available == 0)
        {
            // The server can finish while received data is still waiting to be
            // read, so the transfer is done only when no data is left.
            if (_ftp->data_connected() == FUJI_ERROR::NONE) // done
                break;

            // No bytes in TCP receive buffer right now, but the data connection
            // is still open — the server is still sending.  Busy-wait on the
            // data_connected() check above rather than exiting early.  Without
            // this, large files that span multiple TCP segments get truncated
            // when the receive window empties between bursts.
#ifdef ESP_PLATFORM
            vTaskDelay(1);
#endif
            continue;
        }
        else if (available > 0)
        {
            while (available > 0)
            {
                // Read FTP data
                int to_read = available > COPY_BLK_SIZE ? COPY_BLK_SIZE : available;
                if (_ftp->read_file(buf, to_read) != FUJI_ERROR::NONE)
                {
                    Debug_println("FileSystemFTP::cache_file - FTP read failed");
                    cancel = true;
                    break;
                }
                // Write cache file
                int written = FileCache::write(fc, buf, to_read);
                filesize -= written;
                if (written < to_read)
                {
                    Debug_printf("FileSystemFTP::cache_file - Cache write failed\n");
                    cancel = true;
                    break;
                }
                // Next chunk
                available = _ftp->data_available();
            }

            if (filesize == 0)
                break;
        }
        else if (available < 0)
        {
            Debug_println("FileSystemFTP::cache_file - something went wrong");
            cancel = true;
        }
    }

    // Don't keep part of a file as if it were all of it
    if (filesize != 0 && _ftp->status() >= 400)
    {
        Debug_printf("FileSystemFTP::cache_file - transfer failed, status %d\n", _ftp->status());
        cancel = true;
    }

    // Release copy buffer
    free(buf);

    // Close the data connection and read the server's closing reply, so the
    // next command does not get it
    _ftp->end_transfer();

    if (cancel)
    {
        Debug_println("Cancelled");
        FileCache::remove(fc);
        fh = nullptr;
    }
    else
    {
        Debug_println("File data retrieved");
        fh = FileCache::reopen(fc, mode);
    }
    return fh;
}
#endif //!FNIO_IS_STDIO

bool FileSystemFTP::is_dir(const char *path)
{
    if (ensure_connected().is_error() || path == nullptr)
        return false;

    Debug_printf("FileSystemFTP::is_dir(\"%s\")\n", path);

    // Try to open the path as a directory
    fujiError_t res = _ftp->open_directory(path, "");

    if (res != FUJI_ERROR::NONE)  // open_directory returns FUJI_ERROR::NONE on success
    {
        Debug_printf("Failed to LIST path\n");
        return false;
    }

    // Read the first entry to check if it's a directory
    // TODO
    // For a directory, LIST returns its contents
    string filename;
    long filesz;
    bool is_directory;

    res = _ftp->read_directory(filename, filesz, is_directory);
    if (res == FUJI_ERROR::NONE && !filename.empty())
    {
        // Successfully read an entry
        // If the filename matches the path (or just the basename), it's listing the file itself
        // Some servers return full path, others return just basename

        if (strcmp(path, filename.c_str()) == 0)
        {
            // Full path matches - it's listing the file itself
            Debug_printf("Path is %s (is_dir=%d)\n", is_directory ? "a directory" : "a file", is_directory);
            return is_directory;
        }

        const char *last_slash = strrchr(path, '/');
        const char *basename = last_slash ? last_slash + 1 : path;

        const char *file_last_slash = strrchr(filename.c_str(), '/');
        const char *file_basename = file_last_slash ? file_last_slash + 1 : filename.c_str();

        if (strcmp(basename, file_basename) == 0)
        {
            // Basename matches - it's listing the file itself
            Debug_printf("Path is %s (is_dir=%d)\n", is_directory ? "a directory" : "a file", is_directory);
            return is_directory;
        }
        else
        {
            // Different name - it's listing directory contents
            Debug_printf("Path is a directory (listing contents)\n");
            return true;
        }
    }

    Debug_printf("Could not determine if path is directory\n");
    return false;
}

success_is_true FileSystemFTP::mkdir(const char* path)
{
    if (!_started || path == nullptr)
        RETURN_ERROR_AS_FALSE();

    Debug_printf("FileSystemFTP::mkdir(\"%s\")\n", path);

    // Attempt to create the directory
    if (_ftp->make_directory(path) == FUJI_ERROR::NONE)
    {
        Debug_printf("Directory created successfully\n");
        RETURN_SUCCESS_AS_TRUE();
    }

    Debug_printf("Failed to create directory\n");
    RETURN_ERROR_AS_FALSE();
}

success_is_true FileSystemFTP::rmdir(const char* path)
{
    if (!_started || path == nullptr)
        RETURN_ERROR_AS_FALSE();

    Debug_printf("FileSystemFTP::rmdir(\"%s\")\n", path);

    // Attempt to remove the directory
    if (_ftp->remove_directory(path) == FUJI_ERROR::NONE)
    {
        Debug_printf("Directory removed successfully\n");
        RETURN_SUCCESS_AS_TRUE();
    }

    Debug_printf("Failed to remove directory\n");
    RETURN_ERROR_AS_FALSE();
}

bool FileSystemFTP::dir_exists(const char* path)
{
    // dir_exists is essentially the same as is_dir for FTP
    return is_dir(path);
}

success_is_true FileSystemFTP::fill_dircache(const char *path)
{
    // List FTP directory
    fujiError_t res;
    res = _ftp->open_directory(path, "");

    if (res != FUJI_ERROR::NONE)
    {
        Debug_printf("Failed to open directory\n");
        RETURN_ERROR_AS_FALSE();
    }

    // Populate directory cache with entries
    string filename;
    long filesz;
    bool is_dir;
    fsdir_entry fs_de;

    while (_ftp->read_directory(filename, filesz, is_dir) == FUJI_ERROR::NONE)
    {
        // skip hidden
        if (filename[0] == '.')
            continue;

        fs_de = fsdir_entry();
        strlcpy(fs_de.filename, filename.c_str(), sizeof(fs_de.filename));
        fs_de.isDir = is_dir;
        fs_de.size = (uint32_t)filesz;
        fs_de.modified_time = 0; // TODO
        if (_dircache->add_entry(fs_de).is_error())
            RETURN_ERROR_AS_FALSE();
    }

    RETURN_SUCCESS_AS_TRUE();
}

success_is_true FileSystemFTP::keep_alive()
{
    if (!_started)
        RETURN_ERROR_AS_FALSE();

    // Send NOOP command as lightweight keep-alive
    fujiError_t res = _ftp->keep_alive();

    if (res != FUJI_ERROR::NONE) {
        Debug_printf("FTP keep_alive failed - marking session as disconnected\n");
        _started = false;
    }

    RETURN_SUCCESS_IF(res == FUJI_ERROR::NONE);
}

success_is_true FileSystemFTP::ensure_connected()
{
    // Check if we're actually connected at the FTP protocol level
    if (_started && _ftp && _ftp->control_connected()) {
        RETURN_SUCCESS_AS_TRUE();  // Already connected and verified
    }

    // If we thought we were connected but aren't, mark as disconnected
    if (_started) {
        Debug_printf("FTP control connection lost, attempting reconnect\n");
        _started = false;
    }

    if (!_url || !_ftp) {
        Debug_printf("Cannot connect - missing URL or FTP client\n");
        RETURN_ERROR_AS_FALSE();
    }

    if (_username.empty()) {
        Debug_printf("Cannot connect - credentials not set (start() was never called)\n");
        RETURN_ERROR_AS_FALSE();
    }

    Debug_printf("Attempting to connect to FTP server: %s\n", _url->host.c_str());

    // Attempt to connect using stored credentials
    fujiError_t res = _ftp->login(
        _username.c_str(),
        _password.c_str(),
        _url->host,
        _url->port.empty() ? 21 : atoi(_url->port.c_str())
    );

    if (res != FUJI_ERROR::NONE) {
        Debug_printf("Failed to connect to FTP server\n");
        RETURN_ERROR_AS_FALSE();
    }

    Debug_printf("Successfully connected to FTP server\n");
    _started = true;
    RETURN_SUCCESS_AS_TRUE();
}
