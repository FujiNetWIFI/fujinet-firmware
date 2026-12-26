#ifndef NETWORKPROTOCOLHTTP_H
#define NETWORKPROTOCOLHTTP_H

#include <expat.h>

#include "WebDAV.h"
#include "FS.h"

#ifdef ESP_PLATFORM
#include "fnHttpClient.h"
#define HTTP_CLIENT_CLASS fnHttpClient
#else
#include "mgHttpClient.h"
#define HTTP_CLIENT_CLASS mgHttpClient
#endif

// on Windows/MinGW DELETE is defined already ...
#if defined(_WIN32) && defined(DELETE)
#undef DELETE
#endif

typedef enum class HTTP_CHANMODE : uint8_t {
    BODY            = 0,
    COLLECT_HEADERS = 1,
    GET_HEADERS     = 2,
    SET_HEADERS     = 3,
    SET_POST_DATA   = 4,
} netProtoHTTPChannelMode_t;

typedef enum class HTTP_METHOD {
    GET      = 4,
    DELETE   = 5,
    PUT      = 8,
    DELETE_H = 9,
    GET_H    = 12,
    POST     = 13,
    PUT_H    = 14,
}  httpMethod_t;

class NetworkProtocolHTTP : public NetworkProtocolFS
{
public:
    /**
     * @brief ctor
     * @param rx_buf pointer to receive buffer
     * @param tx_buf pointer to transmit buffer
     * @param sp_buf pointer to special buffer
     * @return a NetworkProtocolFS object
     */
    NetworkProtocolHTTP(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf);

    /**
     * dTOR
     */
    virtual ~NetworkProtocolHTTP();

    /**
     * @brief Set Channel mode (DATA, HEADERS, etc.)
     */
    fujiError_t set_channel_mode(netProtoHTTPChannelMode_t newMode);

    /**
     * @brief Seek within the currently open resource (POINT/NOTE support).
     *        Repositioning is done with an HTTP Range request; only valid for
     *        DATA-mode GET reads. seek(0, SEEK_CUR) reports the current position.
     * @param offset byte offset relative to whence
     * @param whence SEEK_SET, SEEK_CUR, or SEEK_END
     * @return new absolute offset, or -1 on error.
     */
    off_t seek(off_t offset, int whence) override;

    fujiError_t read(unsigned short len) override;

    /**
     * @brief HTTP keeps '?' and '#' as the query and fragment.
     */
    std::string file_path(PeoplesUrlParser *url) override { return url->path; }

protected:
    /**
     * @brief open a file handle to fd
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t open_file_handle() override;

    /**
     * @brief Open directory handle
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t open_dir_handle() override;

    /**
     * @brief Do mount
     * @param url the url to mount
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t mount(PeoplesUrlParser *url) override;

    /**
     * @brief Unmount TNFS server specified in mountInfo.
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t umount() override;

    /**
     * @brief Translate filesystem error codes to Atari error codes. Sets error in Protocol.
     */
    void fserror_to_error() override;

    /**
     * @brief Read from file handle
     * @param buf destination buffer
     * @param len the number of bytes requested
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t read_file_handle(uint8_t *buf, unsigned short len) override;

    /**
     * @brief read next directory entry.
     * @param buf the target buffer
     * @param len length of target buffer
     */
    fujiError_t read_dir_entry(char *buf, unsigned short len) override;

    /**
     * @brief close file handle
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t close_file_handle() override;

    /**
     * @brief Close directory handle
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t close_dir_handle() override;

    /**
     * @brief for len requested, break up into number of required
     *        tnfs_write() blocks.
     * @param len Requested # of bytes.
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t write_file_handle(uint8_t *buf, unsigned short len) override;

    /**
     * @brief return status from channel
     * @param Pointer to NetworkStatus object to inject new data.
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t status_file(NetworkStatus *status) override;

    /**
     * @brief get status of file, filling in filesize. mount() must have already been called.
     */
    fujiError_t stat() override;

    /**
     * @brief Rename file specified by incoming devicespec.
     * @param url pointer to PeoplesUrlParser pointing to file/dest to rename
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t rename(PeoplesUrlParser *url) override;

    /**
     * @brief Delete file specified by incoming devicespec.
     * @param url pointer to PeoplesUrlParser pointing to file to delete
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t del(PeoplesUrlParser *url) override;

    /**
     * @brief Make directory specified by incoming devicespec.
     * @param url pointer to PeoplesUrlParser pointing to file to delete
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t mkdir(PeoplesUrlParser *url) override;

    /**
     * @brief Remove directory specified by incoming devicespec.
     * @param url pointer to PeoplesUrlParser pointing to file to delete
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t rmdir(PeoplesUrlParser *url) override;

private:
    /**
     * The HTTP method, ultimately used in http_transaction()
     */
    httpMethod_t httpMethod = HTTP_METHOD::GET;

    /**
     * The HTTP channel mode, used to distinguish between headers and data
     */
    typedef enum _httpChannelMode
    {
        DATA,
        COLLECT_HEADERS,
        GET_HEADERS,
        SET_HEADERS,
        SEND_POST_DATA
    } HTTPChannelMode;

    HTTPChannelMode httpChannelMode;

    /**
     * The fnHTTPClient object used by the adaptor for HTTP calls
     */
    HTTP_CLIENT_CLASS *client = nullptr;

    /**
     * result code returned by an HTTP verb
     */
    int resultCode = 0;

    /**
     * Headers the client wants us to collect information on if they are seen.
     * The contract is to only collect headers the client is interested in, which they register for before making the request.
     */
    // char *collect_headers[32];
    std::vector<std::string> collect_headers;

    /**
     * Collected headers count
     */
    // size_t collect_headers_count = 0;

    /**
     * Returned headers
     */
    std::vector<std::string> returned_headers;

    /**
     * Returned header cursor
     */
    size_t returned_header_cursor = 0;

    /**
     * Body size (fileSize is reset with this when DATA is engaged)
     */
    int bodySize = 0;

    /**
     * Total size of the open resource, or -1 if not yet known.
     * Used by seek() to bound POINT and compute bytes remaining. Unlike fileSize
     * (bytes remaining) and bodySize (length of the current, possibly-ranged body),
     * this is the full resource length regardless of current position.
     */
    int resourceSize = -1;

    /**
     * Absolute byte offset of the next byte to be read from the resource.
     * Advanced by read_file_handle_data(); reported by NOTE via seek(0, SEEK_CUR).
     */
    off_t filePosition = 0;

    /**
     * POST or PUT Data to send.
     */
    std::string postData;

    /**
     * A PUT body written in DATA mode is complete only at close, so STATUS must not send it.
     */
    bool _putBodyInDataMode = false;

    /**
     * WebDAV handler
     */
    WebDAV webDAV;

    /**
     * Current Directory entry cursor
     */
    std::vector<WebDAV::DAVEntry>::iterator dirEntryCursor;

    /**
     * Do HTTP transaction
     */
    void http_transaction();

    /**
     * @brief read and discard n bytes from the client stream.
     *        Fallback used by seek() when a server ignores the Range request
     *        and returns the full body (HTTP 200) instead of partial (206).
     * @param n number of bytes to discard
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on premature EOF
     */
    fujiError_t skip_bytes(size_t n);

    /**
     * @brief header mode - retrieve requested headers previously collected.
     * @param buf The target buffer
     * @param len The target buffer length
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t read_file_handle_header(uint8_t *buf, unsigned short len);

    /**
     * @brief data mode - read
     * @param buf The target buffer
     * @param len The target buffer length
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t read_file_handle_data(uint8_t *buf, unsigned short len);

    /**
     * @brief header mode - write requested headers to pass into collect_headers.
     * @param buf The source buffer
     * @param len The source buffer length
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t write_file_handle_get_header(uint8_t *buf, unsigned short len);

    /**
     * @brief header mode - write specified header to server
     * @param buf The source buffer
     * @param len The source buffer length
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t write_file_handle_set_header(uint8_t *buf, unsigned short len);

    /**
     * @brief post mode - write specified post data to server
     * @param buf The source buffer
     * @param len The source buffer length
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t write_file_handle_send_post_data(uint8_t *buf, unsigned short len);

    /**
     * @brief data mode - add to the body of a PUT
     * @param buf The source buffer
     * @param len The source buffer length
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t write_file_handle_data(uint8_t *buf, unsigned short len);

    /**
     * @brief Parse directory retrieved from PROPFIND
     * @param buf the source buffer
     * @param len the buffer length
     * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
     */
    fujiError_t parseDir(char *buf, unsigned short len);

    size_t available() override;
};

#endif /* NETWORKPROTOCOLHTTP_H */
