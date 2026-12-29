// Stand-in for lwIP's socket options: fake_httpd.cpp's socket never waits.
#pragma once
#include <sys/time.h>

#ifndef SOL_SOCKET
#define SOL_SOCKET 0xfff
#endif
#ifndef SO_RCVTIMEO
#define SO_RCVTIMEO 0x1006
#endif

namespace fake_lwip
{
    typedef unsigned socklen_t;
    inline int getsockopt(int, int, int, void *, socklen_t *) { return 0; }
    inline int setsockopt(int, int, int, const void *, socklen_t) { return 0; }
}
using namespace fake_lwip;
