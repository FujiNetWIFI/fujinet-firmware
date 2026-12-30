/**
 * NetworkProtocolFTP
 *
 * Implementation
 */

#include "FTP.h"

#include <cstring>

#include "../../include/debug.h"

#include "status_error_codes.h"

#include <vector>


NetworkProtocolFTP::NetworkProtocolFTP(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf)
    : NetworkProtocolFS(rx_buf, tx_buf, sp_buf)
{
    Debug_printf("NetworkProtocolFTP::ctor\r\n");
    rename_implemented = true;
    delete_implemented = true;
    mkdir_implemented = true;
    rmdir_implemented = true;
    ftp = new fnFTP();
}

NetworkProtocolFTP::~NetworkProtocolFTP()
{
    Debug_printf("NetworkProtocolFTP::dtor\r\n");
    delete ftp;
    ftp = nullptr;
}

fujiError_t NetworkProtocolFTP::open_file_handle()
{
    fujiError_t res;

    switch (streamMode)
    {
    case ACCESS_MODE::READ:
        stor = false;
        break;
    case ACCESS_MODE::WRITE:
        stor = true;
        break;
    case ACCESS_MODE::APPEND:
    case ACCESS_MODE::READWRITE:
        error = NDEV_STATUS::NOT_IMPLEMENTED;
        return FUJI_ERROR::UNSPECIFIED;
    default:
        break;
    }

    res = ftp->open_file(opened_path, stor);
    fserror_to_error();
    return res;
}

fujiError_t NetworkProtocolFTP::open_dir_handle()
{
    fujiError_t res;

    res = ftp->open_directory(dir, filename);
    fserror_to_error();
    return res;
}

fujiError_t NetworkProtocolFTP::mount(PeoplesUrlParser *url)
{
    fujiError_t res;
    std::string user = "anonymous", pass = "fujinet@fujinet.online";

    // Credentials in the URL win over NET_USERNAME/NET_PASSWORD, as in SMB.
    if (!url->user.empty())
    {
        user = url->user;
        pass = url->password;
    }
    else if (login != nullptr)
    {
        user = *login;
        pass = *password;
    }

    ftp->set_security(*url);

    // Path isn't used
    int port = atoi(url->port.c_str());
    res = ftp->login(user, pass, url->host, port > 0 ? port : 21);
    fserror_to_error();
    return res;
}

fujiError_t NetworkProtocolFTP::stat()
{
    // A failed SIZE lets resolve() look for a crunched name in the listing;
    // a server without SIZE only costs that extra listing.
    int32_t size = ftp->get_file_size(opened_path);
    if (size < 0)
        return FUJI_ERROR::UNSPECIFIED;
    fileSize = size;
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolFTP::umount()
{
    return ftp->logout();
}

void NetworkProtocolFTP::fserror_to_error()
{
    switch (ftp->status())
    {
    case 110:
    case 120:
    case 125:
    case 150:
    case 200:
    case 202:
    case 211:
    case 212:
    case 213:
    case 214:
    case 215:
    case 220:
    case 221:
    case 225:
    case 227:
    case 228:
    case 229:
    case 230:
    case 231:
    case 232:
    case 234:
    case 250:
    case 257:
    case 300:
    case 331:
    case 332:
    case 350:
        error = NDEV_STATUS::SUCCESS;
        break;
    case 226:
        error = NDEV_STATUS::END_OF_FILE;
        break;
    case 421:
        error = NDEV_STATUS::SERVICE_NOT_AVAILABLE;
        break;
    case 400:
    case 425:
        error = NDEV_STATUS::GENERAL;
        break;
    case 430:
        error = NDEV_STATUS::INVALID_USERNAME_OR_PASSWORD;
        break;
    case 434:
        error = NDEV_STATUS::GENERAL;
        break;
    case 450:
    case 451:
    case 452:
        error = NDEV_STATUS::ACCESS_DENIED;
        break;
    case 500:
    case 501:
    case 502:
    case 503:
    case 504:
    case 530:
    case 532:
    case 534:
    case 551:
    case 552:
    case 553:
        error = NDEV_STATUS::GENERAL;
        break;
    case 550:
        error = NDEV_STATUS::FILE_NOT_FOUND;
        break;
    default:
        error = NDEV_STATUS::GENERAL;
        break;
    }
}

fujiError_t NetworkProtocolFTP::read_file_handle(uint8_t *buf, unsigned short len)
{
    fujiError_t res;

    res = ftp->read_file(buf, len);
    fserror_to_error();
    return res;
}

fujiError_t NetworkProtocolFTP::read_dir_entry(char *buf, unsigned short len)
{
    fujiError_t res;
    std::string filename;
    long filesz;
    bool is_dir;

    res = ftp->read_directory(filename, filesz, is_dir);
    if (res == FUJI_ERROR::NONE)
    {
        strncpy(buf, filename.c_str(), len);
        fileSize = filesz;
        mode = 0775; // TODO
        is_directory = is_dir;
    }
    fserror_to_error();
    return res;
}

fujiError_t NetworkProtocolFTP::close_file_handle()
{
    fujiError_t res;

    res = ftp->close();
    fserror_to_error();
    return res;
}

fujiError_t NetworkProtocolFTP::close_dir_handle()
{
    fujiError_t res;

    res = ftp->close();
    fserror_to_error();
    return res;
}

fujiError_t NetworkProtocolFTP::write_file_handle(uint8_t *buf, unsigned short len)
{
    return ftp->write_file(buf, len);
}

fujiError_t NetworkProtocolFTP::status_file(NetworkStatus *status)
{
    status->connected = ftp->data_connected() != FUJI_ERROR::NONE;
    fserror_to_error();
    status->error = error;

    NetworkProtocol::status(status);
    return FUJI_ERROR::NONE;
}

size_t NetworkProtocolFTP::available()
{
    size_t avail = 0;


    switch (streamType)
    {
    case streamType_t::FILE:
        // read_file() serves receiveBuffer (filled by status()) before the socket
        // and never both at once, so report only what the next READ returns.
        avail = receiveBuffer->length();
        if (!avail)
            avail = ftp->data_available();
        break;
    case DIR:
        avail = receiveBuffer->length();
        if (!avail)
            avail = dirBuffer.length();
        break;
    default:
        abort();
        break;
    }

    return avail;
}
