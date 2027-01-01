#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <thread>

#include "AFPTestServer.h"

extern "C" {
#include "afp_protocol.h"

struct afp_server *helper_connect(int port);
int helper_connect_fails(int port);
int helper_reconnect(struct afp_server *s);
void helper_disconnect(struct afp_server *server);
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
struct afp_file_info;
struct afp_file_info *helper_mount(struct afp_server *server);
int helper_unmount_count(void);
int helper_in_use(struct afp_server *server);
unsigned int helper_file_id(struct afp_file_info *file);
void helper_reap_closed(struct afp_server *server);
void helper_reap_with_request(struct afp_server *server);
int helper_connect_elsewhere(struct afp_server *ended, int port);
int helper_log_in_again(struct afp_server *server);
int helper_reply_finds_request(int wait);
int helper_send_on_broken_socket(struct afp_server *server);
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

// As answer_open_session(), then answers the login with this AFP result.
static void answer_login(int listener, std::atomic<int> &accepted, int32_t result)
{
    answer_open_session(listener, accepted);

    DSIRequest request;
    if (accepted < 0 || read_request(accepted, request).is_error()) return;
    send_reply(accepted, request, {result, {}});
}

static void wait_until_unused(afp_server *server)
{
    for (int tries = 0; tries < 200 && helper_in_use(server); tries++)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    REQUIRE(helper_in_use(server) == 0);
}

// The server ends the session; returns when the client has noticed.
static void end_session(afp_server *server, int peer)
{
    DSIHeader close_session = {};
    close_session.command = DSI_DSICloseSession;
    REQUIRE(afp_sock_write(peer, &close_session, sizeof(close_session)) == sizeof(close_session));
    wait_until_unused(server);
}

// DSIAttention with two bytes of flags: the server shuts down.
static void announce_shutdown(int peer)
{
    struct
    {
        DSIHeader header;
        u16be_t flags;
    } __attribute__((packed)) attention = {};
    attention.header.command = DSI_DSIAttention;
    attention.header.length = sizeof(attention.flags);
    attention.flags = 0x8000;
    REQUIRE(afp_sock_write(peer, &attention, sizeof(attention)) == sizeof(attention));
}

// A server that was logged in and whose session the other side has ended.
static afp_server *ended_server(int listener, int port)
{
    afp_server *server = helper_connect(port);
    REQUIRE(server != nullptr);
    int peer = static_cast<int>(accept(listener, nullptr, nullptr));
    REQUIRE(peer >= 0);
    helper_log_in(server, "user", "server signature");
    end_session(server, peer);
    afp_sock_close(peer);
    return server;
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

TEST_CASE("the server ending a session unmounts its volumes and keeps the event loop running")
{
    REQUIRE(helper_start_loop() == 0);

    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *closed = helper_connect(port);
    REQUIRE(closed != nullptr);
    int peer = static_cast<int>(accept(listener, nullptr, nullptr));
    REQUIRE(peer >= 0);
    afp_file_info *file = helper_mount(closed);
    REQUIRE(file != nullptr);

    end_session(closed, peer);
    CHECK(helper_unmount_count() == 1);

    std::atomic<int> accepted{-1};
    std::thread responder(answer_open_session, listener, std::ref(accepted));
    afp_server *other = helper_failed_login(port);
    CHECK(other != nullptr);
    if (other) CHECK(helper_remove(other) == 0);
    responder.join();

    // The owner may still hold the server and its files until the next connect.
    CHECK(helper_still_listed(closed) == 1);
    CHECK(helper_file_id(file) == 0);
    helper_reap_closed(closed);
    CHECK(helper_still_listed(closed) == 0);

    if (accepted >= 0) afp_sock_close(accepted);
    afp_sock_close(peer);
    afp_sock_close(listener);
}

TEST_CASE("a connection that is lost counts as a session the server ended")
{
    REQUIRE(helper_start_loop() == 0);

    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *lost = helper_connect(port);
    REQUIRE(lost != nullptr);
    int peer = static_cast<int>(accept(listener, nullptr, nullptr));
    REQUIRE(peer >= 0);
    REQUIRE(helper_mount(lost) != nullptr);

    SUBCASE("when it breaks") { afp_sock_close(peer); }
    SUBCASE("when the server says it is shutting down")
    {
        announce_shutdown(peer);
        wait_until_unused(lost);
        afp_sock_close(peer);
    }
    wait_until_unused(lost);

    CHECK(helper_unmount_count() == 1);
    helper_reap_closed(lost);
    CHECK(helper_still_listed(lost) == 0);
    afp_sock_close(listener);
}

// The event loop has to close the socket, or it would go on selecting it.
TEST_CASE("a request that cannot be sent leaves the connection to the event loop")
{
    REQUIRE(helper_start_loop() == 0);

    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *server = helper_connect(port);
    REQUIRE(server != nullptr);
    int peer = static_cast<int>(accept(listener, nullptr, nullptr));
    REQUIRE(peer >= 0);

    CHECK(helper_send_on_broken_socket(server) != 0);
    CHECK(helper_in_use(server) == 1);
    afp_sock_close(peer);
    wait_until_unused(server);

    CHECK(helper_remove(server) == 0);
    afp_sock_close(listener);
}

TEST_CASE("the next connect frees a server that ended its session")
{
    REQUIRE(helper_start_loop() == 0);

    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *ended = ended_server(listener, port);
    afp_sock_close(listener);

    CHECK(helper_connect_elsewhere(ended, port) == 0);
    CHECK(helper_still_listed(ended) == 0);
}

TEST_CASE("an ended server is freed only once no request is left on it")
{
    REQUIRE(helper_start_loop() == 0);

    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *ended = ended_server(listener, port);
    afp_sock_close(listener);

    helper_reap_with_request(ended);
    REQUIRE(helper_still_listed(ended) == 1);
    helper_reap_closed(ended);
    CHECK(helper_still_listed(ended) == 0);
}

TEST_CASE("a server that reconnected after its session ended stays with its owner")
{
    REQUIRE(helper_start_loop() == 0);

    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *server = ended_server(listener, port);

    SUBCASE("when that connection drops")
    {
        REQUIRE(helper_reconnect(server) == 0);
        helper_disconnect(server);
        helper_reap_closed(server);
        REQUIRE(helper_still_listed(server) == 1);
        CHECK(helper_remove(server) == 0);
    }
    SUBCASE("until the server ends the new session too")
    {
        std::atomic<int> accepted{-1};
        std::thread responder(answer_login, listener, std::ref(accepted), 0);
        const int result = helper_log_in_again(server);
        responder.join();
        REQUIRE(result == 0);
        end_session(server, accepted);
        helper_reap_closed(server);
        CHECK(helper_still_listed(server) == 0);
        afp_sock_close(accepted);
    }
    SUBCASE("unless the new login is refused")
    {
        std::atomic<int> accepted{-1};
        std::thread responder(answer_login, listener, std::ref(accepted), kFPUserNotAuth);
        const int result = helper_log_in_again(server);
        responder.join();
        REQUIRE(result != 0);
        helper_disconnect(server);
        helper_reap_closed(server);
        CHECK(helper_still_listed(server) == 0);
        afp_sock_close(accepted);
    }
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

    announce_shutdown(peer);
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

TEST_CASE("a reply finds its request only while a thread waits for it")
{
    const int forever = -1;
    const int not_at_all = 0;
    CHECK(helper_reply_finds_request(forever));
    CHECK(helper_reply_finds_request(5));
    CHECK_FALSE(helper_reply_finds_request(not_at_all));
}
