/**
 * NetworkProtocolTCP
 *
 * TCP Protocol Adapter Implementation
 */

#include "TCP.h"

#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <string.h>
#include "compat_inet.h"

#include "../../include/debug.h"

#include "status_error_codes.h"

#include <vector>

/**
 * @brief ctor
 * @param rx_buf pointer to receive buffer
 * @param tx_buf pointer to transmit buffer
 * @param sp_buf pointer to special buffer
 * @return a NetworkProtocolTCP object
 */
NetworkProtocolTCP::NetworkProtocolTCP(std::string *rx_buf, std::string *tx_buf, std::string *sp_buf)
    : NetworkProtocol(rx_buf, tx_buf, sp_buf)
{
    Debug_printf("NetworkProtocolTCP::ctor\r\n");
    server = nullptr;
}

/**
 * dtor
 */
NetworkProtocolTCP::~NetworkProtocolTCP()
{
    Debug_printf("NetworkProtocolTCP::dtor\r\n");

    if (server != nullptr)
    {
        delete server;
        server = nullptr;
    }
}

/**
 * @brief Open connection to the protocol using URL
 * @param urlParser The URL object passed in to open.
 */
fujiError_t NetworkProtocolTCP::open(PeoplesUrlParser *urlParser,
                                         fileAccessMode_t access,
                                         netProtoTranslation_t translate)
{
    fujiError_t ret = FUJI_ERROR::UNSPECIFIED; // assume error until proven ok

    Debug_printf("NetworkProtocolTCP::open(%s:%s)\r\n", urlParser->host.c_str(), urlParser->port.c_str());

    if (urlParser->host.empty())
    {
        // Open server on port, otherwise, treat as empty socket.
        if (!urlParser->port.empty())
            ret = open_server(urlParser->getPort());
        else
        {
            Debug_printf("Empty socket enabled.\r\n");
            ret = FUJI_ERROR::NONE; // No error.
        }
    }
    else
    {
        if (urlParser->port.empty())
            urlParser->port = "23";

        // open client connection
        ret = open_client(urlParser->host, urlParser->getPort());
    }

    // call base class
    NetworkProtocol::open(urlParser, access, translate);

    return ret;
}

/**
 * @brief Close connection to the protocol.
 */
fujiError_t NetworkProtocolTCP::close()
{
    Debug_printf("NetworkProtocolTCP::close()\r\n");

    NetworkProtocol::close();

    if (client.connected())
    {
        Debug_printf("Closing client socket.\r\n");
        client.stop();
    }

    if (server != nullptr)
    {
        Debug_printf("Closing server socket.\r\n");
        server->stop();
    }

    return FUJI_ERROR::NONE;
}

/**
 * @brief Read up to len bytes into rx_buf: fewer if fewer have arrived, an error if none have.
 * @param len number of bytes to read.
 * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
 */
fujiError_t NetworkProtocolTCP::read(unsigned short len)
{
    unsigned short actual_len = 0;
    std::vector<uint8_t> newData = std::vector<uint8_t>(len);

    Debug_printf("NetworkProtocolTCP::read(%u)\r\n", len);

    if (receiveBuffer->length() == 0)
    {
        // Never blocks, so a short count is just what has arrived so far.
        actual_len = client_read(newData.data(), len);

        if (actual_len == 0)
        {
            error = NDEV_STATUS::SOCKET_TIMEOUT;
            return FUJI_ERROR::UNSPECIFIED;
        }

        // Add new data to buffer.
        receiveBuffer->insert(receiveBuffer->end(), newData.begin(), newData.begin() + actual_len);

        // Translate the freshly-read bytes exactly once.
        return NetworkProtocol::read(actual_len);
    }

    // receiveBuffer already holds translated data (e.g. auto-read during status);
    // return it without translating again, which would corrupt multi-byte native EOLs.
    error = NDEV_STATUS::SUCCESS;
    return FUJI_ERROR::NONE;
}

/**
 * @brief Write len bytes from tx_buf to protocol.
 * @param len The # of bytes to transmit, len should not be larger than buffer.
 * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
 */
fujiError_t NetworkProtocolTCP::write(unsigned short len)
{
    int actual_len = 0;

    Debug_printf("NetworkProtocolTCP::write(%u)\r\n", len);

    // Check for client connection
    if (!client_connected())
    {
        transmitBuffer->clear();
        error = NDEV_STATUS::NOT_CONNECTED;
        return FUJI_ERROR::UNSPECIFIED; // error
    }

    // Call base class to do translation.
    len = translate_transmit_buffer();

    // Do the write to client socket.
    actual_len = client_write(reinterpret_cast<const uint8_t *>(transmitBuffer->data()), len);

    // Sent or not, the data is gone: kept, a later WRITE would resend it and
    // translate it a second time.
    transmitBuffer->clear();

    if (actual_len != len) // write was short.
    {
        Debug_printf("Short send. We sent %u bytes, but asked to send %u bytes.\r\n", actual_len, len);
        // The client stops itself on a send error, so a dead one was reset, not stalled.
        error = client_connected() ? NDEV_STATUS::SOCKET_TIMEOUT : NDEV_STATUS::CONNECTION_RESET;
        return FUJI_ERROR::UNSPECIFIED;
    }

    // Return success
    error = NDEV_STATUS::SUCCESS;

    return FUJI_ERROR::NONE;
}

/**
 * @brief Return protocol status information in provided NetworkStatus object.
 * @param status a pointer to a NetworkStatus object to receive status information
 * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
 */
fujiError_t NetworkProtocolTCP::status(NetworkStatus *status)
{
    if (connectionIsServer == true)
        status_server(status);
    else
        status_client(status);

    NetworkProtocol::status(status);

    return FUJI_ERROR::NONE;
}

#ifdef ESP_PLATFORM
std::optional<size_t> NetworkProtocolTCP::client_wire_status(NetworkStatus &status) const
{
    if (connectionIsServer)
        return std::nullopt;

    const auto ready = client.readiness();
    status.connected = ready.connected;
    status.error = ready.connected ? error : NDEV_STATUS::END_OF_FILE;
    return receiveBuffer->empty() ? ready.pending : receiveBuffer->size();
}
#endif

void NetworkProtocolTCP::status_client(NetworkStatus *status)
{
    status->connected = client_connected();
    status->error = status->connected ? error : NDEV_STATUS::END_OF_FILE;
}

void NetworkProtocolTCP::status_server(NetworkStatus *status)
{
    if (client.connected())
        status_client(status);
    else
    {
        status->connected = server->hasClient();
        status->error = error;
    }
}

size_t NetworkProtocolTCP::available()
{
    size_t avail = receiveBuffer->size();
    if (!avail)
        avail = client_available();
    return avail;
}

bool NetworkProtocolTCP::client_connected()
{
    return client.connected();
}

size_t NetworkProtocolTCP::client_available()
{
    return client.available();
}

size_t NetworkProtocolTCP::client_read(uint8_t *buf, size_t size)
{
    return client.read(buf, size);
}

size_t NetworkProtocolTCP::client_write(const uint8_t *buf, size_t size)
{
    return client.write(buf, size);
}

/**
 * Open a server (listening) connection.
 * @param port bind to port #
 * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
 */
fujiError_t NetworkProtocolTCP::open_server(unsigned short port)
{
    if (port == 0)
    {
        error = NDEV_STATUS::INVALID_DEVICESPEC;
        return FUJI_ERROR::UNSPECIFIED;
    }

    Debug_printf("Binding to port %d\r\n", port);

    server = new fnTcpServer(port);
    int res = server->begin(port);
    connectionIsServer = true;      // set even if we're in error
    if (res == 0)
    {
        Debug_printf("errno = %u\r\n", errno);
        errno_to_error();
        return FUJI_ERROR::UNSPECIFIED;
    }

    return FUJI_ERROR::NONE;
}

/**
 * Open a client connection to host and port.
 * @param hostname The hostname to connect to.
 * @param port the port number to connect to.
 * @return FUJI_ERROR::NONE on success, FUJI_ERROR::UNSPECIFIED on error
 */
fujiError_t NetworkProtocolTCP::open_client(std::string hostname, unsigned short port)
{
    int res = 0;

    connectionIsServer = false;

    Debug_printf("Connecting to host %s port %d\r\n", hostname.c_str(), port);

#ifdef ESP_PLATFORM
    res = client.connect(hostname.c_str(), port);
#else
    res = client.connect(hostname.c_str(), port, 5000); // TODO constant for connect timeout
#endif

    if (res == 0)
    {
        errno_to_error();
        return FUJI_ERROR::UNSPECIFIED; // Error.
    }

    // N: TCP carries interactive traffic (netplay inputs, chat, telnet), a
    // few bytes per write. With Nagle on, each small write waits until the
    // previous one is ACKed: up to a round trip of extra latency every time.
    // The modem and netstream sockets already turn it off.
    client.setNoDelay(true);
    return FUJI_ERROR::NONE; // We're connected.
}

/**
 * Accept a server connection, transfer to client socket.
 */
fujiError_t NetworkProtocolTCP::accept_connection()
{
    if (server == nullptr)
    {
        Debug_printf("Attempted accept connection on NULL server socket. Aborting.\r\n");
        error = NDEV_STATUS::SERVER_NOT_RUNNING;
        return FUJI_ERROR::UNSPECIFIED; // Error
    }

    // Accepting now would close the live session; a waiting caller stays queued.
    if (client.connected())
    {
        error = NDEV_STATUS::CONNECTION_ALREADY_IN_PROGRESS;
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (server->hasClient())
    {
        in_addr_t remoteIP;
        uint16_t remotePort;
        char *remoteIPString;

        client = server->client();

        if (client.connected())
        {
            remoteIP = client.remoteIP();
            remotePort = client.remotePort();
            remoteIPString = compat_inet_ntoa(remoteIP);
            Debug_printf("Accepted connection from %s:%u\r\n", remoteIPString, remotePort);
            error = NDEV_STATUS::SUCCESS; // clear e.g. a prior NO_CONNECTION_WAITING
            return FUJI_ERROR::NONE;
        }
        else
        {
            error = NDEV_STATUS::CONNECTION_RESET;
            Debug_printf("Client immediately disconnected.\r\n");
            return FUJI_ERROR::UNSPECIFIED;
        }
    }

    // Otherwise, we are calling accept on a connection that isn't available.
    error = NDEV_STATUS::NO_CONNECTION_WAITING;
    return FUJI_ERROR::UNSPECIFIED;
}

/**
 * Close client connection.
 */
fujiError_t NetworkProtocolTCP::close_client_connection()
{
    in_addr_t remoteIP;
    uint16_t remotePort;
    char *remoteIPString;

    if (server == nullptr)
    {
        Debug_printf("Attempted close client connection on NULL server socket. Aborting.\r\n");
        error = NDEV_STATUS::SERVER_NOT_RUNNING;
        return FUJI_ERROR::UNSPECIFIED;
    }

    if (!client.connected())
    {
        Debug_printf("Attempted close client with no client connected.\r\n");
        error = NDEV_STATUS::NOT_CONNECTED;
        return FUJI_ERROR::NONE; // nothing to close is not an error
    }

    remoteIP = client.remoteIP();
    remotePort = client.remotePort();
    remoteIPString = compat_inet_ntoa(remoteIP);

    Debug_printf("Disconnecting client %s:%u\r\n", remoteIPString, remotePort);

    // Clear all buffers.
    receiveBuffer->clear();
    transmitBuffer->clear();
    specialBuffer->clear();

    client.stop();

    return FUJI_ERROR::NONE;
}
