/**
 * FTP class for #FujiNet
 */

#ifndef FNFTP_H
#define FNFTP_H

#include <memory>
#include <optional>
#include <sstream>

#include "FtpConnection.h"
#include "fnTcpServer.h"
#include "Protocol.h"

using std::string;

class PeoplesUrlParser;

#define FTP_TIMEOUT 15000 // This is how long we wait for a reply packet from the server
#define FTPS_IMPLICIT_PORT 990 // On this port the server expects TLS from the first byte

class fnFTP
{
public:

    /**
     * ctor
     */
    fnFTP();

    /**
     * dtor
     */
    virtual ~fnFTP();

    /**
     *  Class 'fnFTP' does not have a copy constructor which is recommended since it has dynamic memory/resource allocation(s).
     * Unless these two functions are implemented, they are being deleted so they cannot be used
     */
    fnFTP (const fnFTP&) = delete;
    fnFTP& operator= (const fnFTP&) = delete;

    /**
     * Protect every login from now on with TLS if the URL's scheme is ftps.
     * With ?verify=0 the server's certificate is not checked.
     * @param url URL of the server
     */
    void set_security(const PeoplesUrlParser &url);

    /**
     * Log into FTP server.
     * @param username username for login
     * @param password password for login
     * @param hostname host to login
     * @param port port to login (default 21)
     * @return TRUE on error, FALSE on success
     */
    fujiError_t login(const string &_username, const string &_password, const string &_hostname, unsigned short _port = 21);

    /**
     * Log out of FTP server, closes control connection.
     * @return TRUE on error, FALSE on success.
     */
    fujiError_t logout();

    /**
     * Open file on FTP server
     * @param path to file to open.
     * @param stor TRUE means STOR, otherwise RETR
     * @param offset byte to start the transfer at
     * @return TRUE if error, FALSE if successful.
     */
    fujiError_t open_file(string path, bool stor, unsigned long offset = 0);

    /**
     * @brief can the server start a transfer in the middle of a file?
     */
    bool can_restart();

    /**
     * Open directory on FTP server, grab it, and return back.
     * @param path directory to retrieve.
     * @param pattern pattern to retrieve.
     * @return TRUE if error, FALSE if successful.
     */
    fujiError_t open_directory(string path, string pattern);

    /**
     * Read and return one parsed line of directory
     * @param name pointer to output name
     * @param filesize pointer to output filesize
     * @return TRUE if error, FALSE if successful
     */
    fujiError_t read_directory(string& name, long& filesize, bool &is_dir);

    /**
     * Read file from data socket into buffer.
     * @param buf target buffer
     * @param len length of target buffer
     * @param range_begin optional start byte position for partial file read (0 = no range)
     * @param range_end optional end byte position for partial file read (0 = no range)
     * @return TRUE if error, FALSE if successful.
     */
    fujiError_t read_file(uint8_t* buf, unsigned short len, unsigned long range_begin = 0, unsigned long range_end = 0);

    /**
     * Write file from buffer into data socket.
     * @param buf source buffer
     * @param len length of source buffer
     * @return TRUE if error, FALSE if successful.
     */
    fujiError_t write_file(uint8_t* buf, unsigned short len);

    /**
     * @brief close data and/or control sockets.
     */
    fujiError_t close();

    /**
     * @brief finish a download: close the data socket and wait for the server's closing reply.
     */
    void end_transfer();

    /**
     * @brief parsed out response code from controlResponse
     * @return int containing parsed out response code.
     */
    int status();

    /**
     * @brief return # of bytes waiting in data socket
     * @return # of bytes waiting in data socket
     */
    int data_available();

    /**
     * @brief wait until received data can be read.
     * @return FUJI_ERROR::NONE if there is data. If not, the transfer has ended or, with
     * status() 421, the server sent nothing for FTP_TIMEOUT.
     */
    fujiError_t wait_for_data();

    /**
     * @brief return if data connected
     * @return TRUE if connected, FALSE if disconnected
     */
    fujiError_t data_connected();

    /**
     * @brief return if control connection is active
     * @return TRUE if connected, FALSE if disconnected
     */
    bool control_connected();

    /**
     * Recovery FTP connection.
     * @return TRUE on error, FALSE on success
     */
    fujiError_t reconnect();

    /**
     * @brief get size of file at path
     * @param path path to file
     * @return size of file in bytes, or -1 on error.
     */
    int32_t get_file_size(string path);

protected:
private:
    /**
     * The hostname
     */
    string hostname;

    /* do STOR - file opened for write */
    bool _stor = false;

    /* if to check control channel too while dealing with data channel */
    bool _expect_control_response = false;

    /* FTP status code, taken from FTP server response */
    int _statusCode = 0;

    /**
     * The port number. (21 by default)
     */
    unsigned short control_port = 21;

    /**
     * The certificate check for FTPS; empty for FTP in clear text
     */
    std::optional<TLS_VERIFY> _security;

    /**
     * The control connection
     */
    std::unique_ptr<FtpConnection> control;

    /**
     * The data connection
     */
    std::unique_ptr<FtpConnection> data;

    /**
     * last response from control connection.
     */
    string controlResponse;

    /**
     * Username
     */
    string username;

    /**
     * Password
     */
    string password;

    /**
     * Directory buffer stream
     */
    std::stringstream dirBuffer;

    /**
     * The data port returned by EPSV/PASV
     */
    unsigned short data_port = 0;

    /**
     * TRUE if the data connection for the current transfer is active mode (PORT),
     * meaning the server connects to us rather than the other way around.
     */
    bool _active_mode = false;

    /**
     * Listening socket used for active mode (PORT) data transfers.
     */
    fnTcpServer _active_server;

    /**
     * read and parse control response
     * @return true on error, false on success.
     */
    fujiError_t parse_response();

    /**
     * read single line of control response
     * @return bytes read
     */
    int read_response_line(char *buf, int buflen);

    /**
     * Ask server to prepare a data port for us, trying extended passive mode
     * (EPSV) first, falling back to passive mode (PASV), and finally to
     * active mode (PORT) if both passive attempts fail.
     * @return FUJI_ERROR::UNSPECIFIED if error, FUJI_ERROR::NONE if successful.
     */
    fujiError_t get_data_port();

    /**
     * @brief Try to get a data connection via EPSV (RFC 2428).
     * @return FUJI_ERROR::UNSPECIFIED if error, FUJI_ERROR::NONE if successful.
     */
    fujiError_t get_data_port_epsv();

    /**
     * @brief Try to get a data connection via PASV (RFC 959).
     * @return FUJI_ERROR::UNSPECIFIED if error, FUJI_ERROR::NONE if successful.
     */
    fujiError_t get_data_port_pasv();

    /**
     * @brief Try to get a data connection via PORT/active mode (RFC 959).
     * We open a local listening socket, tell the server about it via PORT,
     * and the actual connection is accepted later in accept_active_connection().
     * @return FUJI_ERROR::UNSPECIFIED if error, FUJI_ERROR::NONE if successful.
     */
    fujiError_t get_data_port_port();

    /**
     * @brief If the current transfer is active mode (PORT), wait for and
     * accept the server's incoming data connection. No-op otherwise.
     * @return FUJI_ERROR::UNSPECIFIED if error (e.g. timed out waiting), FUJI_ERROR::NONE if successful.
     */
    fujiError_t accept_active_connection();

    /**
     * @brief Start TLS on the control connection, before the password goes over it.
     * @return FUJI_ERROR::UNSPECIFIED if the server refuses, FUJI_ERROR::NONE if successful.
     */
    fujiError_t secure_control();

    /**
     * @brief Ask the server to protect the data connections too.
     * @return FUJI_ERROR::UNSPECIFIED if the server refuses, FUJI_ERROR::NONE if successful.
     */
    fujiError_t request_secure_data();

    /**
     * @brief Start TLS on the data connection of a transfer the server has begun. No-op for FTP.
     * @return FUJI_ERROR::UNSPECIFIED if that ended the transfer, FUJI_ERROR::NONE if successful.
     */
    fujiError_t secure_data();

    /**
     * @brief Is response a positive preliminary reply?
     * @return FUJI_ERROR::NONE if it is.
     */
    fujiError_t is_positive_preliminary_reply() { return controlResponse[0] == '1' ? FUJI_ERROR::NONE : FUJI_ERROR::UNSPECIFIED; }

    /**
     * @brief Did the server start a data transfer? RFC 959 allows 125 or 150.
     * @return true or false.
     */
    bool is_transfer_starting()
    {
        return is_positive_preliminary_reply() == FUJI_ERROR::NONE
            && (is_filesystem_related() || _statusCode == 125);
    }

    /**
     * @brief Is response a positive completion reply?
     * @return true or false.
     */
    bool is_positive_completion_reply() { return controlResponse[0] == '2'; }

    /**
     * @brief Is response a positive intermediate reply?
     * @return true or false.
     */
    bool is_positive_intermediate_reply() { return controlResponse[0] == '3'; }

    /**
     * @brief Is response a negative transient reply?
     * @return true or false.
     */
    bool is_negative_transient_reply() { return controlResponse[0] == '4'; }

    /**
     * @brief Is response a negative permanent reply?
     * @return true or false.
     */
    bool is_negative_permanent_reply() { return controlResponse[0] == '5'; }

    /**
     * @brief Is response a protected reply?
     * @return true or false.
     */
    bool is_protected_reply() { return controlResponse[0] == '6'; }

    /**
     * @brief Is response a syntax error?
     * @return true or false.
     */
    bool is_syntax() { return controlResponse[1] == '0'; }

    /**
     * @brief Is response informational?
     * @return true or false.
     */
    bool is_informational() { return controlResponse[1] == '1'; }

    /**
     * @brief Is response referring to a change in connection state?
     * @return true or false.
     */
    bool is_connection() { return controlResponse[1] == '2'; }

    /**
     * @brief Is response referring to an authoeization/authentication issue?
     * @return true or false.
     */
    bool is_authentication() { return controlResponse[1] == '3'; }

    /**
     * @brief IS response filesystem related?
     * @return true or false.
     */
    bool is_filesystem_related() { return controlResponse[1] == '5'; }

    /**
     * @brief Perform USER command on open control connection
     */
    void USER();

    /**
     * @brief Perform PASS command on open control connection
     */
    void PASS();

    /**
     * @brief Ask for TLS on the control connection (RFC 4217)
     */
    void AUTH();

    /**
     * @brief Set the protection buffer size, always 0 with TLS; required before PROT
     */
    void PBSZ();

    /**
     * @brief Ask for TLS on the data connections
     */
    void PROT();

    /**
     * @brief Perform TYPE I command on open control connection
     */
    void TYPE();

    /**
     * @brief Log out.
     */
    void QUIT();

    /**
     * @brief Enter extended passive mode (RFC 2428)
     */
    void EPSV();

    /**
     * @brief Enter passive mode (RFC 959)
     */
    void PASV();

    /**
     * @brief Enter active mode (RFC 959), telling the server our IP/port to connect to.
     * @param h1,h2,h3,h4 our IP address octets
     * @param port our listening port
     */
    void PORT(uint8_t h1, uint8_t h2, uint8_t h3, uint8_t h4, uint16_t port);

    /**
     * @brief Ask server to retrieve path
     * @param path path to retrieve.
     */
    void RETR(string path);

    /**
     * @brief Ask server to start the next transfer at offset
     * @param offset byte to start at
     */
    void REST(unsigned long offset);

    /**
     * @brief change current directory to path.
     * @param path path to change directory to.
     */
    void CWD(string path);

    /**
     * @brief ask server for directory listing.
     * @param path path of directory listing
     * @param pattern requested pattern
     */
    void LIST(string path, string pattern);

    /**
     * @brief ask server to abort current transfer
     */
    void ABOR();

    /**
     * @brief ask server to store path
     * @param path path to store
     */
    void STOR(string path);

    /**
     * @brief send RANG command to server for partial file transfer (RFC 3659)
     * @param start start byte position
     * @param end end byte position
     */
    void RANG(unsigned long start, unsigned long end);

    /**
     * @brief ask server to get size of file at path
     * @param path path to file
     */
    void SIZE(string path);

    /**
     * @brief send NOOP command to server
     */
    void NOOP();

public:
    /**
     * Delete file on FTP server
     * @param path path to file to delete.
     * @return TRUE if error, FALSE if successful.
     */
    fujiError_t delete_file(string path);

    /**
     * Rename file on FTP server
     * @param pathFrom original file path
     * @param pathTo new file path
     * @return TRUE if error, FALSE if successful.
     */
    fujiError_t rename_file(string pathFrom, string pathTo);

    /**
     * Create directory on FTP server
     * @param path path of directory to create.
     * @return TRUE if error, FALSE if successful.
     */
    fujiError_t make_directory(string path);

    /**
     * Remove directory on FTP server
     * @param path path of directory to remove.
     * @return TRUE if error, FALSE if successful.
     */
    fujiError_t remove_directory(string path);

    /**
     * Send NOOP command as lightweight keep-alive
     * @return TRUE on success, FALSE on error.
     */
    fujiError_t keep_alive();

protected:
    /**
     * @brief send DEL (or DELE) command to server to delete file
     * @param path path of file to delete.
     */
    void DELE(string path);

    /**
     * @brief send RNFR/RNTO commands to server to rename file
     * @param pathFrom original path
     * @param pathTo new path
     */
    void RNFR(string pathFrom);
    void RNTO(string pathTo);

    /**
     * @brief send MKD command to server to make directory
     * @param path path of directory to create.
     */
    void MKD(string path);

    /**
     * @brief send RMD command to server to remove directory
     * @param path path of directory to remove.
     */
    void RMD(string path);

private:
    /**
     * Range start position for partial file transfer
     */
    unsigned long _range_begin = 0;

    /**
     * Range end position for partial file transfer
     */
    unsigned long _range_end = 0;
};

#endif /* FNFTP_H */
