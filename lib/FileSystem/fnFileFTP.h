#ifndef FN_FILEFTP_H
#define FN_FILEFTP_H

#include "fnio.h"

#ifndef FNIO_IS_STDIO

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>

#include "fnFile.h"
#include "fnFTP.h"
#include "global_types.h"

/*
 * FileHandlerFTP - read-only FileHandler that reads a file while the server
 * sends it, instead of downloading all of it first.
 *
 * Only a window of the file is in memory. A seek outside it stops the transfer
 * and starts a new one at the new offset (REST). Each open file has its own
 * connection, because an FTP connection carries one transfer at a time.
 */
class FileHandlerFTP : public FileHandler
{
private:
    struct FreeDeleter
    {
        void operator()(uint8_t *ptr) const { free(ptr); }
    };

    std::unique_ptr<fnFTP> _ftp;
    std::string _path;
    long _size;
    long _position = 0;

    std::unique_ptr<uint8_t, FreeDeleter> _window;
    long _window_start = 0;
    long _window_len = 0;

    bool _transferring = false;
    bool _eof = false;

    FileHandlerFTP(std::unique_ptr<fnFTP> ftp, const std::string &path, long size);

    long window_end() const { return _window_start + _window_len; }

    success_is_true fill_window();
    success_is_true start_transfer();
    success_is_true receive();
    void stop_transfer();

public:
    // ftp is logged in and used by nothing else. Returns nullptr if the server
    // cannot start a transfer in the middle of a file.
    static FileHandlerFTP *create(std::unique_ptr<fnFTP> ftp, const std::string &path, long size);

    int close(bool destroy = true) override;
    int seek(long int off, int whence) override;
    long int tell() override;
    size_t read(void *ptr, size_t size, size_t count) override;
    size_t write(const void *ptr, size_t size, size_t count) override;
    int flush() override;
    int eof() override;
};

/*
 * FileHandlerFTPUpload - write-only FileHandler that sends a file to the server
 * while it is written, over a connection of its own.
 *
 * What was sent cannot be changed any more, so only seeks forward can be written
 * after; the gap is filled with zeros. The server says whether it has stored the
 * file when the transfer ends, so only close() knows if the upload worked.
 */
class FileHandlerFTPUpload : public FileHandler
{
private:
    std::unique_ptr<fnFTP> _ftp;
    long _sent = 0;
    long _position = 0;
    bool _open = true;
    success_is_true _outcome = success_is_true(true);

    explicit FileHandlerFTPUpload(std::unique_ptr<fnFTP> ftp);

    size_t send(const uint8_t *data, size_t len);
    success_is_true fill_gap();
    success_is_true finish();

public:
    // ftp is logged in and used by nothing else. Returns nullptr if the server
    // does not accept the file.
    static FileHandlerFTPUpload *create(std::unique_ptr<fnFTP> ftp, const std::string &path);
    ~FileHandlerFTPUpload();

    int close(bool destroy = true) override;
    int seek(long int off, int whence) override;
    long int tell() override;
    size_t read(void *ptr, size_t size, size_t count) override;
    size_t write(const void *ptr, size_t size, size_t count) override;
    int flush() override;
};

#endif // !FNIO_IS_STDIO

#endif // FN_FILEFTP_H
