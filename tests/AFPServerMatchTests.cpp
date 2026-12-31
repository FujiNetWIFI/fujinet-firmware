#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include "server_match.h"

#include <cstdint>
#include <cstring>

// Ports are opaque to the comparison, so byte order does not matter here.
static sockaddr_in ipv4(const uint8_t (&bytes)[4], uint16_t port)
{
    sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    std::memcpy(&addr.sin_addr, bytes, sizeof(bytes));
    addr.sin_port = port;
    return addr;
}

static sockaddr_in6 ipv6(uint8_t last, uint16_t port)
{
    sockaddr_in6 addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin6_family = AF_INET6;
    uint8_t bytes[16] = {0xfd, 0x00};
    bytes[15] = last;
    std::memcpy(&addr.sin6_addr, bytes, sizeof(bytes));
    addr.sin6_port = port;
    return addr;
}

template <typename T> static const sockaddr *generic(const T &addr)
{
    return reinterpret_cast<const sockaddr *>(&addr);
}

static addrinfo entry(const sockaddr *addr, addrinfo *next)
{
    addrinfo info;
    std::memset(&info, 0, sizeof(info));
    info.ai_addr = const_cast<sockaddr *>(addr);
    info.ai_next = next;
    return info;
}

TEST_CASE("sockaddr: same IPv4 address and port match")
{
    auto addr = ipv4({192, 168, 1, 10}, 548);
    auto other = ipv4({192, 168, 1, 10}, 548);
    CHECK(afp_sockaddr_equal(generic(addr), generic(other)) == 1);
}

TEST_CASE("sockaddr: padding does not affect the result")
{
    auto addr = ipv4({192, 168, 1, 10}, 548);
    auto other = ipv4({192, 168, 1, 10}, 548);
    std::memset(other.sin_zero, 0xAA, sizeof(other.sin_zero));
    CHECK(afp_sockaddr_equal(generic(addr), generic(other)) == 1);
}

TEST_CASE("sockaddr: a different port is a different server")
{
    auto addr = ipv4({192, 168, 1, 10}, 548);
    auto other = ipv4({192, 168, 1, 10}, 5548);
    CHECK(afp_sockaddr_equal(generic(addr), generic(other)) == 0);
}

TEST_CASE("sockaddr: a different address is a different server")
{
    auto addr = ipv4({192, 168, 1, 10}, 548);
    auto other = ipv4({192, 168, 1, 11}, 548);
    CHECK(afp_sockaddr_equal(generic(addr), generic(other)) == 0);
}

TEST_CASE("sockaddr: IPv6 compares address and port")
{
    auto addr = ipv6(1, 548);
    auto same = ipv6(1, 548);
    auto other_addr = ipv6(2, 548);
    auto other_port = ipv6(1, 5548);
    CHECK(afp_sockaddr_equal(generic(addr), generic(same)) == 1);
    CHECK(afp_sockaddr_equal(generic(addr), generic(other_addr)) == 0);
    CHECK(afp_sockaddr_equal(generic(addr), generic(other_port)) == 0);
}

TEST_CASE("sockaddr: IPv4 never matches IPv6")
{
    auto addr = ipv4({192, 168, 1, 10}, 548);
    auto other = ipv6(1, 548);
    CHECK(afp_sockaddr_equal(generic(addr), generic(other)) == 0);
}

TEST_CASE("sockaddr: NULL and unknown families never match")
{
    auto addr = ipv4({192, 168, 1, 10}, 548);
    CHECK(afp_sockaddr_equal(nullptr, generic(addr)) == 0);
    CHECK(afp_sockaddr_equal(generic(addr), nullptr) == 0);
    CHECK(afp_sockaddr_equal(nullptr, nullptr) == 0);

    sockaddr unknown_a, unknown_b;
    std::memset(&unknown_a, 0, sizeof(unknown_a));
    std::memset(&unknown_b, 0, sizeof(unknown_b));
    unknown_a.sa_family = AF_UNSPEC;
    unknown_b.sa_family = AF_UNSPEC;
    CHECK(afp_sockaddr_equal(&unknown_a, &unknown_b) == 0);
}

TEST_CASE("addrinfo: finds the address anywhere in a resolved list")
{
    auto first = ipv6(1, 548);
    auto second = ipv4({192, 168, 1, 10}, 548);
    addrinfo tail = entry(generic(second), nullptr);
    addrinfo head = entry(generic(first), &tail);

    auto connected = ipv4({192, 168, 1, 10}, 548);
    auto absent = ipv4({192, 168, 1, 99}, 548);
    CHECK(afp_addrinfo_has(&head, generic(connected)) == 1);
    CHECK(afp_addrinfo_has(&head, generic(first)) == 1);
    CHECK(afp_addrinfo_has(&head, generic(absent)) == 0);
}

TEST_CASE("addrinfo: empty list, NULL address and NULL entries")
{
    auto addr = ipv4({192, 168, 1, 10}, 548);
    addrinfo tail = entry(generic(addr), nullptr);
    addrinfo head = entry(nullptr, &tail);

    CHECK(afp_addrinfo_has(nullptr, generic(addr)) == 0);
    CHECK(afp_addrinfo_has(&head, nullptr) == 0);
    CHECK(afp_addrinfo_has(&head, generic(addr)) == 1);
}

TEST_CASE("user: exact, case-sensitive match")
{
    CHECK(afp_same_user("alice", "alice") == 1);
    CHECK(afp_same_user("alice", "bob") == 0);
    CHECK(afp_same_user("Alice", "alice") == 0);
    CHECK(afp_same_user("alice", "alic") == 0);
}

TEST_CASE("user: NULL is the guest user")
{
    CHECK(afp_same_user(nullptr, "") == 1);
    CHECK(afp_same_user("", nullptr) == 1);
    CHECK(afp_same_user(nullptr, nullptr) == 1);
    CHECK(afp_same_user("", "alice") == 0);
    CHECK(afp_same_user(nullptr, "alice") == 0);
}

TEST_CASE("login: shared only once it has completed, and only with its user")
{
    CHECK(afp_login_reusable(1, "alice", "alice") == 1);
    CHECK(afp_login_reusable(0, "alice", "alice") == 0);
    CHECK(afp_login_reusable(1, "alice", "bob") == 0);
    CHECK(afp_login_reusable(1, "", nullptr) == 1);
}

TEST_CASE("login: a guest is never handed a server that has not logged in")
{
    CHECK(afp_login_reusable(0, "", "") == 0);
    CHECK(afp_login_reusable(0, nullptr, nullptr) == 0);
}
