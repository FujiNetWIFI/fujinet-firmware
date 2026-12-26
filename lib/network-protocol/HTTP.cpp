/**
 * HTTP implementation
 */

#define VERBOSE_HTTP 1
#define VERBOSE_PROTOCOL 1

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "HTTP.h"

#include "../../include/debug.h"

#include "status_error_codes.h"
#include "utils.h"
#include "string_utils.h"
#include "compat_string.h"

#include <vector>

/**
 Modes and the N: HTTP Adapter:

Aux1 values
===========

4 = GET, with filename translation, URL encoding.
5 = DELETE, no headers
6 = PROPFIND, WebDAV directory
8 = PUT, write data to server, XIO used to toggle headers to get versus data write
9 = DELETE, with headers
12 = GET, pure and unmolested
13 = POST, write sends post data to server, read grabs response, XIO used to change write behavior, toggle headers to get or headers to set.
14 = PUT, write sends post data to server, read grabs response, XIO used to change write behavior, toggle headers to get or headers to set.
DELETE, MKCOL, RMCOL, COPY, MOVE, are all handled via idempotent XIO commands.
DELETE can be done via special/XIO if you do not want to handle the response, otherwise use aux1=5/9 with normal open/read.
*/

NetworkProtocolHTTP::NetworkProtocolHTTP(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf)
    : NetworkProtocolFS(rx_buf, tx_buf, sp_buf)
{
    rename_implemented = true;
    delete_implemented = true;
    mkdir_implemented = true;
    rmdir_implemented = true;
    fileSize = 0;
    resultCode = 0;
    // collect_headers_count = 0;
    returned_header_cursor = 0;
    httpChannelMode = DATA;
}

NetworkProtocolHTTP::~NetworkProtocolHTTP()
{
    if (client)
        delete(client);
}

fujiError_t NetworkProtocolHTTP::set_channel_mode(netProtoHTTPChannelMode_t newMode)
{
    fujiError_t err = FUJI_ERROR::NONE;

#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::special_set_channel_mode(%u)\r\n", httpChannelMode);
#endif

    receiveBuffer->clear();
    transmitBuffer->clear();

    switch (newMode)
    {
    case HTTP_CHANMODE::BODY:
        httpChannelMode = DATA;
        fileSize = bodySize;
        break;
    case HTTP_CHANMODE::COLLECT_HEADERS:
        httpChannelMode = COLLECT_HEADERS;
        break;
    case HTTP_CHANMODE::GET_HEADERS:
        returned_header_cursor = 0;
        httpChannelMode = GET_HEADERS;
        break;
    case HTTP_CHANMODE::SET_HEADERS:
        httpChannelMode = SET_HEADERS;
        break;
    case HTTP_CHANMODE::SET_POST_DATA:
        httpChannelMode = SEND_POST_DATA;
        break;
    default:
        error = NDEV_STATUS::INVALID_COMMAND;
        err = FUJI_ERROR::UNSPECIFIED;
    }

    return err;
}

fujiError_t NetworkProtocolHTTP::open_file_handle()
{
#ifdef VERBOSE_PROTOCOL
    Debug_printv("NetworkProtocolHTTP::open_file_handle() aux1[%d]\r\n", (int) streamMode);
#endif
    error = NDEV_STATUS::SUCCESS;

    // Somehow streamMode got abused into dual citizenship of also
    // representing the HTTP method. Cast it to httpMethod then
    // normalize it.

    httpMethod = (httpMethod_t) streamMode;

    switch (httpMethod)
    {
    case HTTP_METHOD::GET:      // GET with no headers, filename resolve
    case HTTP_METHOD::GET_H:    // GET with ability to set headers, no filename resolve.
        httpMethod = HTTP_METHOD::GET;
        break;
    case HTTP_METHOD::PUT:      // WRITE, filename resolve, ignored if not found.
    case HTTP_METHOD::PUT_H:    // PUT with ability to set headers, no filename resolve
        httpMethod = HTTP_METHOD::PUT;
        break;
    case HTTP_METHOD::DELETE:   // DELETE with no headers
    case HTTP_METHOD::DELETE_H: // DELETE with ability to set headers
        httpMethod = HTTP_METHOD::DELETE;
        break;
    case HTTP_METHOD::POST:     // POST can set headers, also no filename resolve
        httpMethod = HTTP_METHOD::POST;
        break;
    default:
        error = NDEV_STATUS::NOT_IMPLEMENTED;
        return FUJI_ERROR::UNSPECIFIED;
    }

    // This is set IF we came back through here via resolve().
    if (resultCode > 399)
    {
        fserror_to_error();
        return FUJI_ERROR::UNSPECIFIED;
    }

    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::open_dir_handle()
{
    int len, actual_len;

#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::open_dir_handle()\r\n");
#endif

    if (client != nullptr)
    {
        delete client;
        client = new HTTP_CLIENT_CLASS();
        client->begin(opened_url->url);
    }

    // client->begin already called in mount()
    resultCode = client->PROPFIND(HTTP_CLIENT_CLASS::webdav_depth::DEPTH_1,
    "<?xml version=\"1.0\"?>\r\n"
    "<D:propfind xmlns:D=\"DAV:\">\r\n"
    "<D:prop>\r\n<D:displayname />\r\n<D:getcontentlength /><D:resourcetype /></D:prop>\r\n"
    "</D:propfind>\r\n");

    // If Method not allowed, try GET.
    if (resultCode == 405 || resultCode == 408)
    {
        httpMethod = HTTP_METHOD::GET;
        http_transaction();
        return FUJI_ERROR::NONE;
    }

    if (resultCode > 399)
    {
#ifdef VERBOSE_PROTOCOL
        Debug_printf("Could not do PROPFIND. Result code %u\r\n", resultCode);
#endif
        fserror_to_error();
        return FUJI_ERROR::UNSPECIFIED;
    }

    // Setup XML WebDAV parser
    if (webDAV.begin_parser())
    {
#ifdef VERBOSE_PROTOCOL
        Debug_printf("Failed to setup parser.\r\n");
#endif
        error = NDEV_STATUS::GENERAL;
        return FUJI_ERROR::UNSPECIFIED;
    }

    std::vector<uint8_t> buf;

    // Process all response chunks
    while ( !client->is_transaction_done() || client->available() > 0)
    {
        len = client->available();
        if (len > 0)
        {
#ifdef VERBOSE_PROTOCOL
            Debug_printf("data available %d ...\n", len);
#endif
            // increase chunk buffer if necessary
            if (len >= buf.size())
                buf.resize(len+1); // +1 for '\0'

            // Grab the buffer
            actual_len = client->read(buf.data(), len);

            if (actual_len != len)
            {
#ifdef VERBOSE_PROTOCOL
                Debug_printf("Expected %d bytes, actually got %d bytes.\r\n", len, actual_len);
#endif
                error = NDEV_STATUS::GENERAL;
                break;
            }
            buf[len] = '\0'; // make buffer C string compatible for Debug_printf()

            // Parse the buffer
            if (webDAV.parse((char *)buf.data(), len, false))
            {
#ifdef VERBOSE_PROTOCOL
                Debug_printf("Could not parse buffer, returning 144\r\n");
#endif
                error = NDEV_STATUS::GENERAL;
                break;
            }
        }
        else if (len == 0)
        {
#ifdef VERBOSE_PROTOCOL
            Debug_println("waiting for data\r\n");
#endif
#ifdef ESP_PLATFORM
            vTaskDelay(100 / portTICK_PERIOD_MS); // TBD !!!
#endif
        }
        else // if (len < 0)
        {
#ifdef VERBOSE_PROTOCOL
            Debug_println("ERROR: negative length returned from client->available()\r\n");
#endif
            error = NDEV_STATUS::GENERAL;
            break;
        }
    }

    if (error != NDEV_STATUS::SUCCESS)
    {
#ifdef VERBOSE_PROTOCOL
        Debug_printf("NetworkProtocolHTTP::open_dir_handle() - error %u\r\n", (uint8_t) error);
#endif
        webDAV.end_parser(true); // release parser resources + clear collected entries
        return FUJI_ERROR::UNSPECIFIED;
    }

    // finish parsing (not sure if this is necessary)
    webDAV.parse(nullptr, 0, true);

    // Release parser resources (keep directory entries)
    webDAV.end_parser();

    // Scoot to beginning of directory entries.
    dirEntryCursor = webDAV.rewind();

    if (client != nullptr)
    {
        delete client;
        client = new HTTP_CLIENT_CLASS();
        client->begin(opened_url->url);
    }

    // Directory parsed, ready to be returned by read_dir_entry()
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::mount(PeoplesUrlParser *url)
{
#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::mount(%s)\r\n", url->url.c_str());
#endif

    // fix scheme because esp-idf hates uppercase for some #()$@ reason.
    if (url->scheme == "HTTP")
    {
        url->scheme = "http";
        url->rebuildUrl();
    }
    else if (url->scheme == "HTTPS")
    {
        url->scheme = "https";
        url->rebuildUrl();
    }

    if (client)
        delete client;

    client = new HTTP_CLIENT_CLASS();

    // fileSize = 65535;

    if (streamMode == ACCESS_MODE::DIRECTORY)
    {
        util_replaceAll(url->path, "*.*", "");
        url->rebuildUrl();
    }

    if (streamMode == ACCESS_MODE::READ || streamMode == ACCESS_MODE::WRITE)
    {
        // We are opening a file, URL encode the path.
        std::string encoded = mstr::urlEncode(url->path);
        url->path = encoded;
        url->rebuildUrl();
    }

    return client->begin(url->url) ? FUJI_ERROR::NONE : FUJI_ERROR::UNSPECIFIED;
}

fujiError_t NetworkProtocolHTTP::umount()
{
#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::umount()\r\n");
#endif

    if (client == nullptr)
        return FUJI_ERROR::NONE;

    delete client;
    client = nullptr;

    return FUJI_ERROR::NONE;
}

void NetworkProtocolHTTP::fserror_to_error()
{
    switch (resultCode)
    {
    case 901: // Fake HTTP status code indicating connection error
        error = NDEV_STATUS::NOT_CONNECTED;
        break;
    case 200:
    case 201:
    case 202:
    case 203:
    case 204:
    case 205:
    case 206:
    case 207:
    case 208:
    case 226:
        error = NDEV_STATUS::SUCCESS;
        break;
    case 401: // Unauthorized
    case 402:
    case 403: // Forbidden
    case 407:
        error = NDEV_STATUS::INVALID_USERNAME_OR_PASSWORD;
        break;
    case 404:
    case 410:
        error = NDEV_STATUS::FILE_NOT_FOUND;
        break;
    case 405:
        error = NDEV_STATUS::NOT_IMPLEMENTED;
        break;
    case 408:
        error = NDEV_STATUS::GENERAL_TIMEOUT;
        break;
    case 423:
    case 451:
        error = NDEV_STATUS::ACCESS_DENIED;
        break;
    case 400: // Bad request
    case 406: // not acceptable
    case 409:
    case 411:
    case 412:
    case 413:
    case 414:
    case 415:
    case 416:
    case 417:
    case 418:
    case 421:
    case 422:
    case 424:
    case 425:
    case 426:
    case 428:
    case 429:
    case 431:
        error = NDEV_STATUS::CLIENT_GENERAL;
        break;
    case 500:
    case 501:
    case 502:
    case 503:
    case 504:
    case 505:
    case 506:
    case 507:
    case 508:
    case 510:
    case 511:
        error = NDEV_STATUS::SERVER_GENERAL;
        break;
    default:
        error = NDEV_STATUS::GENERAL;
        break;
    }
}

fujiError_t NetworkProtocolHTTP::status_file(NetworkStatus *status)
{
    // if (fromInterrupt == false)
    //     Debug_printf("Channel mode is %u\r\n", httpChannelMode);

    if (client == nullptr) {
        status->connected = 0;
        status->error = NDEV_STATUS::GENERAL;
        return FUJI_ERROR::UNSPECIFIED;
    }

    switch (httpChannelMode)
    {
    case DATA:
    {
        if (!fromInterrupt && resultCode == 0 && !_putBodyInDataMode)
        {
#ifdef VERBOSE_PROTOCOL
            Debug_printf("calling http_transaction\r\n");
#endif
            http_transaction();
        }
        // As in NetworkProtocolFS::status_file().
        if (netproto_is_translation_enabled(translation_mode))
            NetworkProtocol::status(status);
        auto available = client->available() + receiveBuffer->size();
        status->connected = client->is_transaction_done() ? 0 : 1;

        if (available == 0 && client->is_transaction_done() && error == NDEV_STATUS::SUCCESS)
            status->error = NDEV_STATUS::END_OF_FILE;
        else
            status->error = error;
        // Debug_printf("NetworkProtocolHTTP::status_file DATA, available: %d, s.rxBW: %d, s.conn: %d, s.err: %d\r\n", available, status->rxBytesWaiting, status->connected, status->error);
        return FUJI_ERROR::NONE;
    }
    case SET_HEADERS:
    case COLLECT_HEADERS:
    case SEND_POST_DATA:
        status->error = NDEV_STATUS::SUCCESS;
        // Debug_printf("NetworkProtocolHTTP::status_file SH/CH/SPD, s.rxBW: %d, s.conn: %d, s.err: %d\r\n", status->rxBytesWaiting, status->connected, status->error);
        return FUJI_ERROR::NONE;
    case GET_HEADERS:
        if (resultCode == 0)
            http_transaction();
        status->connected = 0; // so that we always ask in this mode.
        status->error = returned_header_cursor >= returned_headers.size() && error == NDEV_STATUS::SUCCESS ? NDEV_STATUS::END_OF_FILE : error;
        // Debug_printf("NetworkProtocolHTTP::status_file GH, s.rxBW: %d, s.conn: %d, s.err: %d\r\n", status->rxBytesWaiting, status->connected, status->error);
        return FUJI_ERROR::NONE;
    default:
        Debug_printf("ERROR: Unknown httpChannelMode: %d\r\n", httpChannelMode);
        return FUJI_ERROR::UNSPECIFIED;
    }
}

fujiError_t NetworkProtocolHTTP::read(unsigned short len)
{
    if (httpChannelMode != GET_HEADERS)
        return NetworkProtocolFS::read(len);

    // Headers are translated when they are collected; a second pass would double a CR LF.
    if (resultCode == 0)
        http_transaction();

    const netProtoTranslation_t mode = translation_mode;
    translation_mode = NETPROTO_TRANS::NONE;
    const fujiError_t err = NetworkProtocolFS::read(len);
    translation_mode = mode;
    return err;
}

fujiError_t NetworkProtocolHTTP::read_file_handle(uint8_t *buf, unsigned short len)
{
#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::read_file_handle(%p,%u)\r\n", buf, len);
#endif
    switch (httpChannelMode)
    {
    case DATA:
        return read_file_handle_data(buf, len);
    case COLLECT_HEADERS:
    case SET_HEADERS:
    case SEND_POST_DATA:
        error = NDEV_STATUS::WRITE_ONLY;
        return FUJI_ERROR::UNSPECIFIED;
    case GET_HEADERS:
        return read_file_handle_header(buf, len);
    default:
        return FUJI_ERROR::UNSPECIFIED;
    }
}

fujiError_t NetworkProtocolHTTP::read_file_handle_header(uint8_t *buf, unsigned short len)
{
    if (returned_header_cursor >= returned_headers.size())
    {
        error = NDEV_STATUS::END_OF_FILE;
        return FUJI_ERROR::UNSPECIFIED;
    }
    memcpy(buf, returned_headers[returned_header_cursor++].data(), len);
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::read_file_handle_data(uint8_t *buf, unsigned short len)
{
    int actual_len;

#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::read_file_handle_data()\r\n");
#endif

    if (resultCode == 0)
        http_transaction();

    actual_len = client->read(buf, len);

    // Track absolute position so NOTE (seek(0, SEEK_CUR)) reports bytes fetched.
    if (actual_len > 0)
        filePosition += actual_len;

    return len != actual_len ? FUJI_ERROR::UNSPECIFIED : FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::read_dir_entry(char *buf, unsigned short len)
{
    fujiError_t err = FUJI_ERROR::NONE;

#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::read_dir_entry(%p,%u)\r\n", buf, len);
#endif

    if (dirEntryCursor != webDAV.entries.end())
    {
        strlcpy(buf, dirEntryCursor->filename.c_str(), len);
        fileSize = atoi(dirEntryCursor->fileSize.c_str());
        is_directory = dirEntryCursor->isDir;
        ++dirEntryCursor;
#ifdef VERBOSE_PROTOCOL
        Debug_printf("Returning: %s, %u, %s\r\n", buf, fileSize, is_directory ? "DIR" : "FILE");
#endif
    }
    else
    {
        // EOF
        error = NDEV_STATUS::END_OF_FILE;
        err = FUJI_ERROR::UNSPECIFIED;
    }

    return err;
}

fujiError_t NetworkProtocolHTTP::close_file_handle()
{
#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::close_file_Handle()\r\n");
#endif

    if (client != nullptr)
    {
        if (httpMethod == HTTP_METHOD::PUT && resultCode == 0)
            http_transaction();
        client->close();

        // resultCode 0 means no transaction ever ran on this channel: the GET is
        // deferred until the first read, so an opened-but-unread channel is normal.
        // fserror_to_error() would map 0 to GENERAL and fail a clean close.
        if (resultCode == 0)
        {
            error = NDEV_STATUS::SUCCESS;
            return FUJI_ERROR::NONE;
        }
        fserror_to_error();
    }

    return (error == NDEV_STATUS::SUCCESS ? FUJI_ERROR::NONE : FUJI_ERROR::UNSPECIFIED);
}

fujiError_t NetworkProtocolHTTP::close_dir_handle()
{
#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::close_dir_handle()\r\n");
#endif
    webDAV.clear(); // release directory entries
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::write_file_handle(uint8_t *buf, unsigned short len)
{
#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::write_file_handle(%p,%u)\r\n", buf, len);
#endif

    switch (httpChannelMode)
    {
    case DATA:
        return write_file_handle_data(buf, len);
    case COLLECT_HEADERS:
        return write_file_handle_get_header(buf, len);
    case SET_HEADERS:
        return write_file_handle_set_header(buf, len);
    case SEND_POST_DATA:
        return write_file_handle_send_post_data(buf, len);
    case GET_HEADERS:
        error = NDEV_STATUS::READ_ONLY;
        return FUJI_ERROR::UNSPECIFIED;
    default:
        return FUJI_ERROR::UNSPECIFIED;
    }
}

fujiError_t NetworkProtocolHTTP::write_file_handle_get_header(uint8_t *buf, unsigned short len)
{
    if (httpMethod != HTTP_METHOD::GET)
    {
        error = NDEV_STATUS::NOT_IMPLEMENTED;
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (len > 0) {
        unsigned char lastChar = buf[len - 1];
        if (lastChar == 0x9B || lastChar == '\r' || lastChar == '\n') {
            len--;
        }
    }
    std::string requestedHeader(reinterpret_cast<const char*>(buf), len);

#ifdef VERBOSE_PROTOCOL
    Debug_printf("collect_headers[%lu,%u] = \"%s\"\r\n", (unsigned long)collect_headers.size(), len, requestedHeader.c_str());
#endif

    // Add result to header vector.
    collect_headers.push_back(std::move(requestedHeader)); // Use std::move to avoid copying the string
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::write_file_handle_set_header(uint8_t *buf, unsigned short len)
{
    std::string incomingHeader = std::string((char *)buf, len);
    size_t pos = incomingHeader.find('\x9b');

    // Erase ATASCII EOL if present
    if (pos != std::string::npos)
        incomingHeader.erase(pos);

    // Find delimiter
    pos = incomingHeader.find(":");

    if (pos == std::string::npos)
        return FUJI_ERROR::UNSPECIFIED;

    std::string key(incomingHeader.substr(0, pos));
    std::string val(incomingHeader.substr(pos + 1));
    util_string_trim(key);
    util_string_trim(val);

#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::write_file_set_header(%s,%s)\r\n", key.c_str(), val.c_str());
#endif

    client->set_header(key.c_str(), val.c_str());
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::write_file_handle_send_post_data(uint8_t *buf, unsigned short len)
{
    if (httpMethod != HTTP_METHOD::POST && httpMethod != HTTP_METHOD::PUT)
    {
        error = NDEV_STATUS::INVALID_COMMAND;
        return FUJI_ERROR::UNSPECIFIED;
    }

    postData += std::string((char *)buf, len);
    return FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::write_file_handle_data(uint8_t *buf, unsigned short len)
{
    if (httpMethod == HTTP_METHOD::PUT)
    {
        postData += std::string((char *)buf, len);
        _putBodyInDataMode = true;
        return FUJI_ERROR::NONE; // come back here later.
    }

    error = NDEV_STATUS::INVALID_COMMAND;
    return FUJI_ERROR::UNSPECIFIED;
}

fujiError_t NetworkProtocolHTTP::stat()
{
    fujiError_t ret = FUJI_ERROR::NONE;
    return ret; // short circuit it for now.

#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::stat(%s)\r\n", opened_url->url.c_str());
#endif

    if (streamMode != ACCESS_MODE::READ) // only for READ FILE
        return FUJI_ERROR::NONE;   // We don't care.

    // Since we know client is active, we need to destroy it.
    delete client;

    // Temporarily use client to do the HEAD request
    client = new HTTP_CLIENT_CLASS();
    client->begin(opened_url->url);
    resultCode = client->HEAD();
    fserror_to_error();

    if ((resultCode == 0) || (resultCode > 399))
        ret = FUJI_ERROR::UNSPECIFIED;
    else
    {
        // We got valid data, set filesize, then close and dispose of client.
        fileSize = client->available();

        client->close();
        delete client;

        // Recreate it for the rest of resolve()
        client = new HTTP_CLIENT_CLASS();
        ret = client->begin(opened_url->url) ? FUJI_ERROR::NONE : FUJI_ERROR::UNSPECIFIED;
        resultCode = 0; // so GET will actually happen.
    }

    return ret;
}

void NetworkProtocolHTTP::http_transaction()
{
    if ((streamMode != ACCESS_MODE::READ) && (streamMode != ACCESS_MODE::WRITE) && !collect_headers.empty())
    {
        client->create_empty_stored_headers(collect_headers);
    }

    switch (httpMethod)
    {
    case HTTP_METHOD::GET:
        resultCode = client->GET();
        break;
    case HTTP_METHOD::POST:
        resultCode = client->POST(postData.c_str(), postData.size());
        break;
    case HTTP_METHOD::PUT:
        resultCode = client->PUT(postData.c_str(), postData.size());
        break;
    case HTTP_METHOD::DELETE:
        resultCode = client->DELETE();
        break;
    default:
        abort();
        break;
    }

    // the appropriate headers to be collected should have now been done, so let's put their values into returned_headers
    if ((streamMode != ACCESS_MODE::READ) && (streamMode != ACCESS_MODE::WRITE) && (!collect_headers.empty()))
    {
#ifdef VERBOSE_PROTOCOL
        Debug_printf("setting returned_headers (count =%u)\r\n", client->get_header_count());
#endif

        for (const auto& header_pair : client->get_stored_headers()) {
            std::string &header = returned_headers.emplace_back(header_pair.second);
            netproto_translate_to_computer(header, translation_mode, native_eol);
            header += native_eol;
        }
    }

    fserror_to_error();
    bodySize = client->content_length();
    if (bodySize <= 0)
        bodySize = client->available();
    fileSize = bodySize;

    // This path is always a position-0 (non-ranged) request, so the body length
    // is the full resource size. Seed the seek() bookkeeping accordingly.
    resourceSize = bodySize;
    filePosition = 0;
#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::http_transaction() done, resultCode=%d, fileSize=%u\r\n", resultCode, fileSize);
#endif
}

fujiError_t NetworkProtocolHTTP::skip_bytes(size_t n)
{
    uint8_t scratch[512];

    while (n > 0)
    {
        int chunk = (int)std::min<size_t>(n, sizeof(scratch));
        int got = client->read(scratch, chunk);
        if (got <= 0)
            return FUJI_ERROR::UNSPECIFIED; // premature EOF / error
        n -= (size_t)got;
    }

    return FUJI_ERROR::NONE;
}

off_t NetworkProtocolHTTP::seek(off_t offset, int whence)
{
#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::seek(%lld,%d)\r\n", (long long)offset, whence);
#endif

    // Seeking only makes sense for a DATA-mode GET body read. Header/POST channel
    // modes and PUT/POST/DELETE methods are not seekable.
    if (client == nullptr || httpChannelMode != DATA || httpMethod != HTTP_METHOD::GET)
        return -1;

    // NOTE (tell): report current position without perturbing the stream.
    if (whence == SEEK_CUR && offset == 0)
        return filePosition;

    off_t newPos;
    switch (whence)
    {
    case SEEK_SET:
        newPos = offset;
        break;
    case SEEK_CUR:
        newPos = filePosition + offset;
        break;
    case SEEK_END:
        // SEEK_END needs the total size up front; run the initial transaction if
        // nothing has been fetched yet so resourceSize is populated.
        if (resourceSize < 0 && resultCode == 0)
            http_transaction();
        if (resourceSize < 0)
            return -1;
        newPos = (off_t)resourceSize + offset;
        break;
    default:
        return -1;
    }

    if (newPos < 0)
        return -1;

    // Re-request the body from newPos via a Range header. Reuse the client object
    // instead of reallocating it: begin() rebuilds the connection cheaply, whereas
    // a new client would reload the whole system cert store (on PC) every seek.
    client->set_keep_alive(true);
    if (!client->begin(opened_url->url))
    {
        resultCode = 901; // Fake HTTP status code indicating connection error
        fserror_to_error();
        return -1;
    }

    char range[32];
    snprintf(range, sizeof(range), "bytes=%lld-", (long long)newPos);
    client->set_header("Range", range);

    resultCode = client->GET();
    fserror_to_error();

    if (resultCode == 416 || resultCode > 399) // Range Not Satisfiable / other error
        return -1;

    if (resultCode == 206)
    {
        // Partial Content: stream is positioned at newPos; content_length is the
        // number of bytes remaining from here to the end.
        resourceSize = client->content_length() + (int)newPos;
    }
    else
    {
        // Server ignored the Range (200 OK): body starts at 0, so emulate the seek
        // by discarding newPos bytes from the stream.
        resourceSize = client->content_length();
        if (skip_bytes((size_t)newPos) != FUJI_ERROR::NONE)
            return -1;
    }

    if (newPos > resourceSize)
        return -1;

    filePosition = newPos;
    fileSize = resourceSize - (int)newPos; // fileSize is treated as bytes remaining
    receiveBuffer->clear();

    return newPos;
}

fujiError_t NetworkProtocolHTTP::rename(PeoplesUrlParser *url)
{
    if (NetworkProtocolFS::rename(url) != FUJI_ERROR::NONE)
        return FUJI_ERROR::UNSPECIFIED;

    url->path = url->path.substr(0, url->path.find(","));

    mount(url);

    resultCode = client->MOVE(destFilename.c_str(), true);
    fserror_to_error();

    umount();

    return resultCode > 399 ? FUJI_ERROR::UNSPECIFIED : FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::del(PeoplesUrlParser *url)
{
#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::del(%s,%s)", url->host.c_str(), url->path.c_str());
#endif
    mount(url);

    resultCode = client->DELETE();
    fserror_to_error();

    umount();

    return resultCode > 399 ? FUJI_ERROR::UNSPECIFIED : FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::mkdir(PeoplesUrlParser *url)
{
#ifdef VERBOSE_PROTOCOL
    Debug_printf("NetworkProtocolHTTP::mkdir(%s,%s)", url->host.c_str(), url->path.c_str());
#endif

    mount(url);

    resultCode = client->MKCOL();

    umount();

    return resultCode > 399 ? FUJI_ERROR::UNSPECIFIED : FUJI_ERROR::NONE;
}

fujiError_t NetworkProtocolHTTP::rmdir(PeoplesUrlParser *url)
{
    return del(url);
}

size_t NetworkProtocolHTTP::available()
{
    if (streamType == streamType_t::DIR)
        return NetworkProtocolFS::available();

    size_t avail = 0;

    if (client == nullptr)
        return 0;

    switch (httpChannelMode)
    {
    case DATA:
        // As in NetworkProtocolFS::available(): what the next READ returns.
        avail = receiveBuffer->size();
        if (!avail)
            avail = client->available();
        break;
    case SET_HEADERS:
    case COLLECT_HEADERS:
    case SEND_POST_DATA:
        break;
    case GET_HEADERS:
        if (resultCode == 0)
            http_transaction();
        if (returned_header_cursor < returned_headers.size())
            avail = returned_headers[returned_header_cursor].size();
        break;
    default:
        Debug_printf("ERROR: Unknown httpChannelMode: %d\r\n", httpChannelMode);
        break;
    }

    return avail;
}
