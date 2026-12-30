#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

#include "AFPTestServer.h"

extern "C" {
struct afp_server *helper_connect(int port);
int helper_connect_fails(int port);
int helper_reconnect(struct afp_server *s);
int helper_list_length(int limit);
void helper_log_in(struct afp_server *server, const char *user, const char *signature);
struct afp_server *helper_find_by_address(int port, const char *user);
struct afp_server *helper_find_by_signature(const char *signature, const char *user);
void helper_watch_shutdown_notice(void);
int helper_notice_started(void);
int helper_notice_done(void);
int helper_start_loop(void);
struct afp_server *helper_failed_login(int port);
int helper_still_listed(struct afp_server *s);
int helper_remove(struct afp_server *s);
}

struct OpenSessionOption
{
    uint8_t type; // 0 is the size of the largest request.
    uint8_t length;
    u32be_t value;
} __attribute__((packed));

// Accepts one connection and answers its DSIOpenSession, then holds it open.
static void answer_open_session(int listener, std::atomic<int> &accepted)
{
    int fd = static_cast<int>(accept(listener, nullptr, nullptr));
    accepted = fd;
    if (fd < 0) return;

    DSIRequest request;
    if (read_request(fd, request).is_error()) return;
    OpenSessionOption quantum = {};
    quantum.length = sizeof(quantum.value);
    quantum.value = 4096;
    send_reply(fd, request, {0, wire_bytes(quantum)});
}

TEST_CASE("a server whose login failed is still the caller's to remove")
{
    REQUIRE(helper_start_loop() == 0);

    int port = 0;
    int listener = listen_on_loopback(port);
    std::atomic<int> accepted{-1};
    std::thread responder(answer_open_session, listener, std::ref(accepted));

    afp_server *s = helper_failed_login(port);
    REQUIRE(s != nullptr);
    const bool listed = helper_still_listed(s) == 1;
    CHECK(listed);
    if (listed)
    {
        CHECK(helper_remove(s) == 0);
        CHECK(helper_still_listed(s) == 0);
    }

    responder.join();
    if (accepted >= 0) afp_sock_close(accepted);
    afp_sock_close(listener);
}

TEST_CASE("reconnecting a listed server does not list it twice")
{
    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *server = helper_connect(port);
    REQUIRE(server != nullptr);
    const int before = helper_list_length(1000);
    REQUIRE(before > 0);

    REQUIRE(helper_reconnect(server) == 0);

    REQUIRE(helper_list_length(1000) == before);
    CHECK(helper_remove(server) == 0);
    CHECK(helper_list_length(1000) == before - 1);
    afp_sock_close(listener);
}

TEST_CASE("removing a server waits for the thread that handles its attention packet")
{
    REQUIRE(helper_start_loop() == 0);

    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *server = helper_connect(port);
    REQUIRE(server != nullptr);
    int peer = static_cast<int>(accept(listener, nullptr, nullptr));
    REQUIRE(peer >= 0);
    helper_watch_shutdown_notice();

    // DSIAttention with two bytes of flags: the server shuts down.
    struct
    {
        DSIHeader header;
        u16be_t flags;
    } __attribute__((packed)) attention = {};
    attention.header.command = DSI_DSIAttention;
    attention.header.length = sizeof(attention.flags);
    attention.flags = 0x8000;
    REQUIRE(afp_sock_write(peer, &attention, sizeof(attention)) == sizeof(attention));
    for (int tries = 0; tries < 200 && !helper_notice_started(); tries++)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    REQUIRE(helper_notice_started() == 1);

    CHECK(helper_remove(server) == 0);
    CHECK(helper_notice_done() == 1);
    afp_sock_close(peer);
    afp_sock_close(listener);
}

static const char sig_a[16] = {'s', 'e', 'r', 'v', 'e', 'r', '-', 'A'};
static const char sig_b[16] = {'s', 'e', 'r', 'v', 'e', 'r', '-', 'B'};

TEST_CASE("a connection that has not logged in is never handed out, even to a guest")
{
    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *probe = helper_connect(port);
    REQUIRE(probe != nullptr);

    CHECK(helper_find_by_address(port, "") == nullptr);
    CHECK(helper_find_by_address(port, nullptr) == nullptr);
    CHECK(helper_remove(probe) == 0);
    afp_sock_close(listener);
}

TEST_CASE("two users on one server each get their own login")
{
    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *alice = helper_connect(port);
    REQUIRE(alice != nullptr);
    helper_log_in(alice, "alice", sig_a);

    CHECK(helper_find_by_address(port, "alice") == alice);
    CHECK(helper_find_by_address(port, "bob") == nullptr);
    CHECK(helper_find_by_address(port, "") == nullptr);
    CHECK(helper_find_by_signature(sig_a, "alice") == alice);
    CHECK(helper_find_by_signature(sig_a, "bob") == nullptr);
    CHECK(helper_find_by_signature(sig_b, "alice") == nullptr);

    afp_server *bob = helper_connect(port);
    REQUIRE(bob != nullptr);
    helper_log_in(bob, "bob", sig_a);

    CHECK(helper_find_by_address(port, "alice") == alice);
    CHECK(helper_find_by_address(port, "bob") == bob);
    CHECK(helper_find_by_signature(sig_a, "alice") == alice);
    CHECK(helper_find_by_signature(sig_a, "bob") == bob);

    CHECK(helper_remove(alice) == 0);
    CHECK(helper_remove(bob) == 0);
    afp_sock_close(listener);
}

// Whether the failed server is freed shows only under LeakSanitizer.
TEST_CASE("a server that does not answer leaves nothing in the list")
{
    int port = 0;
    afp_sock_close(listen_on_loopback(port));
    const int before = helper_list_length(1000);

    CHECK(helper_connect_fails(port) == 1);
    CHECK(helper_list_length(1000) == before);
}

TEST_CASE("the same address on another port is another server")
{
    int port = 0, other_port = 0;
    int listener = listen_on_loopback(port);
    int other = listen_on_loopback(other_port);
    afp_server *alice = helper_connect(port);
    REQUIRE(alice != nullptr);
    helper_log_in(alice, "alice", sig_a);

    CHECK(helper_find_by_address(port, "alice") == alice);
    CHECK(helper_find_by_address(other_port, "alice") == nullptr);
    CHECK(helper_remove(alice) == 0);
    afp_sock_close(listener);
    afp_sock_close(other);
}
