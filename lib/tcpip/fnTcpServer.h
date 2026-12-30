/* Modified version of ESP-Arduino WiFiServer.cpp/h */
#ifndef _FN_TCPSERVER_H_
#define _FN_TCPSERVER_H_

#include "fnTcpClient.h"


class fnTcpServer
{
  private:
    int _sockfd = -1;
    int _accepted_sockfd = -1;
    uint16_t _port;
    uint16_t _bound_port = 0;
    uint8_t _max_clients;
    bool _listening = false;
    bool _noDelay = false;

  public:
    void listenOnLocalhost(){}

    fnTcpServer(uint16_t port=80, uint8_t max_clients=4): _port(port), _max_clients(max_clients){}
    ~fnTcpServer(){ stop(); }

    int begin() { return begin(_port); }
    int begin(uint16_t port); // 0 lets the OS pick a free port, see port()

    // Port of the last successful bind; useful after begin(0) requests an OS-assigned ephemeral port.
    uint16_t port() const { return _bound_port; }

    fnTcpClient accept(){ return client(); }
    void setNoDelay(bool nodelay) { _noDelay = nodelay; };
    bool getNoDelay() {return _noDelay; };
    int setTimeout(uint32_t seconds);
    void setMaxClients(int maxClients) { _max_clients = maxClients; }

    bool hasClient();
    fnTcpClient client();

    void stop();

    operator bool(){ return _listening; }
};


#endif // _FN_TCPSERVER_H_
