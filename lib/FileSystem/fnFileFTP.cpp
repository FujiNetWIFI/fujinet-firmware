#include "fnFileFTP.h"

#ifndef FNIO_IS_STDIO

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <new>

#ifdef ESP_PLATFORM
#include <esp_heap_caps.h>
#endif

#include "../../include/debug.h"
#include "fnSystem.h"

// Also how far a forward seek reads on before a new transfer is cheaper
#define FTP_STREAM_WINDOW 65536
#define FTP_STREAM_POLL_MS 10
#define FTP_UPLOAD_CHUNK 4096

static uint8_t *window_alloc()
{
#ifdef ESP_PLATFORM
    return static_cast<uint8_t *>(
        heap_caps_malloc(FTP_STREAM_WINDOW, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
    return static_cast<uint8_t *>(malloc(FTP_STREAM_WINDOW));
#endif
}

FileHandlerFTP::FileHandlerFTP(std::unique_ptr<fnFTP> ftp, const std::string &path, long size)
    : _ftp(std::move(ftp)), _path(path), _size(size), _window(window_alloc())
{
}

FileHandlerFTP *FileHandlerFTP::create(std::unique_ptr<fnFTP> ftp, const std::string &path, long size)
{
    if (ftp == nullptr || size < 0 || !ftp->can_restart())
        return nullptr;

    std::unique_ptr<FileHandlerFTP> handler(
        new (std::nothrow) FileHandlerFTP(std::move(ftp), path, size));
    if (handler == nullptr || handler->_window == nullptr)
    {
        Debug_println("FileHandlerFTP::create - out of memory");
        return nullptr;
    }

    Debug_printf("FileHandlerFTP::create - streaming \"%s\", size=%ld\r\n", path.c_str(), size);
    return handler.release();
}

// Start sending at _position, with an empty window
success_is_true FileHandlerFTP::start_transfer()
{
    stop_transfer();
    _window_start = _position;
    _window_len = 0;

    // The server may have ended an idle connection
    _transferring = _ftp->open_file(_path, false, _position) == FUJI_ERROR::NONE
        || (_ftp->reconnect() == FUJI_ERROR::NONE
            && _ftp->open_file(_path, false, _position) == FUJI_ERROR::NONE);
    RETURN_SUCCESS_IF(_transferring);
}

void FileHandlerFTP::stop_transfer()
{
    if (_transferring)
        _ftp->end_transfer();
    _transferring = false;
}

// Wait for data and add what has arrived to the window
success_is_true FileHandlerFTP::receive()
{
    int waited = 0;
    while (_ftp->data_available() <= 0)
    {
        // The end of the transfer can show up together with its last data
        if (_ftp->data_connected() == FUJI_ERROR::NONE && _ftp->data_available() <= 0)
            RETURN_ERROR_AS_FALSE();
        if (waited >= FTP_TIMEOUT)
            RETURN_ERROR_AS_FALSE();
        fnSystem.delay(FTP_STREAM_POLL_MS);
        waited += FTP_STREAM_POLL_MS;
    }

    if (_window_len == FTP_STREAM_WINDOW)
    {
        _window_start = window_end();
        _window_len = 0;
    }

    long room = std::min<long>(FTP_STREAM_WINDOW - _window_len, _size - window_end());
    while (room > 0)
    {
        long chunk = std::min<long>({room, _ftp->data_available(), UINT16_MAX});
        if (chunk <= 0)
            break;
        if (_ftp->read_file(_window.get() + _window_len, chunk) != FUJI_ERROR::NONE)
            RETURN_ERROR_AS_FALSE();
        _window_len += chunk;
        room -= chunk;
    }

    // Some servers finish only after our end of the connection is closed
    if (window_end() >= _size)
        stop_transfer();
    RETURN_SUCCESS_AS_TRUE();
}

// Get the byte at _position into the window
success_is_true FileHandlerFTP::fill_window()
{
    bool restarted = false;
    while (_position < _window_start || _position >= window_end())
    {
        bool ahead = _transferring && _position >= window_end()
            && _position - window_end() < FTP_STREAM_WINDOW;
        if (ahead && receive().is_success())
            continue;

        // A transfer can be cut off while the file sits idle: resume it once
        if (restarted)
        {
            stop_transfer();
            RETURN_ERROR_AS_FALSE();
        }
        restarted = true;
        if (start_transfer().is_error())
            RETURN_ERROR_AS_FALSE();
    }
    RETURN_SUCCESS_AS_TRUE();
}

size_t FileHandlerFTP::read(void *ptr, size_t size, size_t count)
{
    if (ptr == nullptr || size == 0 || count == 0)
        return 0;

    size_t wanted = size * count;
    size_t copied = 0;
    while (copied < wanted)
    {
        if (_position >= _size)
        {
            _eof = true;
            break;
        }
        if (fill_window().is_error())
        {
            Debug_printf("FileHandlerFTP::read - failed at %ld, status %d\r\n", _position, _ftp->status());
            errno = EIO;
            break;
        }

        size_t chunk = std::min<size_t>(wanted - copied, window_end() - _position);
        memcpy(static_cast<uint8_t *>(ptr) + copied, _window.get() + (_position - _window_start), chunk);
        copied += chunk;
        _position += chunk;
    }
    return copied / size;
}

size_t FileHandlerFTP::write(const void *ptr, size_t size, size_t count)
{
    errno = EBADF;
    return 0;
}

int FileHandlerFTP::seek(long int off, int whence)
{
    long target;
    switch (whence)
    {
    case SEEK_SET:
        target = off;
        break;
    case SEEK_CUR:
        target = _position + off;
        break;
    case SEEK_END:
        target = _size + off;
        break;
    default:
        target = -1;
        break;
    }

    if (target < 0)
    {
        errno = EINVAL;
        return -1;
    }

    // read() moves the transfer, so seeking to the end for the size costs nothing
    _position = target;
    _eof = false;
    return 0;
}

long int FileHandlerFTP::tell()
{
    return _position;
}

int FileHandlerFTP::flush()
{
    return 0;
}

int FileHandlerFTP::eof()
{
    return _eof ? 1 : 0;
}

int FileHandlerFTP::close(bool destroy)
{
    if (destroy)
        delete this;
    return 0;
}

FileHandlerFTPUpload::FileHandlerFTPUpload(std::unique_ptr<fnFTP> ftp)
    : _ftp(std::move(ftp))
{
}

FileHandlerFTPUpload::~FileHandlerFTPUpload()
{
    finish();
}

FileHandlerFTPUpload *FileHandlerFTPUpload::create(std::unique_ptr<fnFTP> ftp, const std::string &path)
{
    if (ftp == nullptr || ftp->open_file(path, true) != FUJI_ERROR::NONE)
    {
        errno = EACCES;
        return nullptr;
    }
    return new (std::nothrow) FileHandlerFTPUpload(std::move(ftp));
}

size_t FileHandlerFTPUpload::send(const uint8_t *data, size_t len)
{
    size_t done = 0;
    while (done < len && !_failed)
    {
        size_t chunk = std::min<size_t>(len - done, FTP_UPLOAD_CHUNK);
        if (_ftp->write_file(const_cast<uint8_t *>(data) + done, chunk) != FUJI_ERROR::NONE)
        {
            // Part of the chunk may have been sent, so nothing can follow it
            Debug_printf("FileHandlerFTPUpload::send - failed at %ld\r\n", _sent);
            _failed = true;
            break;
        }
        done += chunk;
        _sent += chunk;
    }
    return done;
}

success_is_true FileHandlerFTPUpload::fill_gap()
{
    static const uint8_t zeros[512] = {};
    while (_sent < _position && !_failed)
        send(zeros, std::min<long>(_position - _sent, sizeof(zeros)));
    RETURN_SUCCESS_IF(!_failed);
}

size_t FileHandlerFTPUpload::write(const void *ptr, size_t size, size_t count)
{
    if (ptr == nullptr || size == 0 || count == 0)
        return 0;
    if (!_open || _position < _sent)
    {
        errno = _open ? ESPIPE : EBADF;
        _failed = true;
        return 0;
    }

    size_t done = 0;
    if (fill_gap().is_success())
        done = send(static_cast<const uint8_t *>(ptr), size * count);
    if (_failed)
        errno = EIO;
    _position = _sent;
    return done / size;
}

size_t FileHandlerFTPUpload::read(void *ptr, size_t size, size_t count)
{
    errno = EBADF;
    return 0;
}

int FileHandlerFTPUpload::seek(long int off, int whence)
{
    long target;
    switch (whence)
    {
    case SEEK_SET:
        target = off;
        break;
    case SEEK_CUR:
        target = _position + off;
        break;
    case SEEK_END:
        target = _sent + off;
        break;
    default:
        target = -1;
        break;
    }

    if (target < 0)
    {
        errno = EINVAL;
        return -1;
    }
    _position = target;
    return 0;
}

long int FileHandlerFTPUpload::tell()
{
    return _position;
}

int FileHandlerFTPUpload::flush()
{
    return 0;
}

success_is_true FileHandlerFTPUpload::finish()
{
    if (_open)
    {
        _open = false;
        if (_ftp->close() != FUJI_ERROR::NONE)
            _failed = true;
        if (_failed)
            Debug_printf("FileHandlerFTPUpload::finish - not stored, status %d\r\n", _ftp->status());
    }
    RETURN_SUCCESS_IF(!_failed);
}

int FileHandlerFTPUpload::close(bool destroy)
{
    int result = 0;
    if (finish().is_error())
    {
        errno = EIO;
        result = -1;
    }
    if (destroy)
        delete this;
    return result;
}

#endif // !FNIO_IS_STDIO
