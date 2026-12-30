// Stand-in for lwIP's socket options: fake_httpd.cpp's socket never waits.
#pragma once
#include <sys/time.h>

#define SHUT_RD 0
#define SHUT_RDWR 2

#ifndef SOL_SOCKET
#define SOL_SOCKET 0xfff
#endif
#ifndef SO_RCVTIMEO
#define SO_RCVTIMEO 0x1006
#endif

namespace fake_lwip
{
    typedef unsigned socklen_t;
    inline int setsockopt_failing = 0; // which of the next calls fails, 1 is the first
    inline int getsockopt(int, int, int, void *, socklen_t *) { return 0; }
    inline int setsockopt(int, int, int, const void *, socklen_t)
    {
        return setsockopt_failing && --setsockopt_failing == 0 ? -1 : 0;
    }
    int shutdown(int sockfd, int how); // in fake_httpd.cpp
}
using namespace fake_lwip;
