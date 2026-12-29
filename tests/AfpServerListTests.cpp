#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

#include "global_types.h"

extern "C" {
#include "afp_socket.h"

struct afp_server;
struct afp_server *helper_connect(int port);
int helper_reconnect(struct afp_server *s);
void helper_disconnect(struct afp_server *server);
int helper_list_length(int limit);
void helper_log_in(struct afp_server *server, const char *user, const char *signature);
struct afp_server *helper_find_by_address(int port, const char *user);
struct afp_server *helper_find_by_signature(const char *signature, const char *user);
void helper_start_loop(void);
struct afp_server *helper_failed_login(int port);
int helper_still_listed(struct afp_server *s);
int helper_remove(struct afp_server *s);
struct afp_file_info;
struct afp_file_info *helper_mount(struct afp_server *server);
int helper_unmount_count(void);
int helper_in_use(struct afp_server *server);
unsigned int helper_file_id(struct afp_file_info *file);
void helper_reap_closed(struct afp_server *server);
int helper_connect_elsewhere(struct afp_server *ended, int port);
int helper_log_in_again(struct afp_server *server);
}

#ifdef _WIN32
#include <ws2tcpip.h>

// Not cleaned up: the event loop uses Winsock until the process ends.
static const int winsock_started = [] {
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa);
}();
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#endif

static int listen_on_loopback(int &port)
{
    int fd = static_cast<int>(socket(AF_INET, SOCK_STREAM, 0));
    REQUIRE(fd >= 0);
    sockaddr_in sa;
    std::memset(&sa, 0, sizeof(sa));
    sa.sin_family = AF_INET;
    sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    sa.sin_port = 0;
    REQUIRE(bind(fd, reinterpret_cast<sockaddr *>(&sa), sizeof(sa)) == 0);
    REQUIRE(listen(fd, 8) == 0);
    socklen_t len = sizeof(sa);
    REQUIRE(getsockname(fd, reinterpret_cast<sockaddr *>(&sa), &len) == 0);
    port = ntohs(sa.sin_port);
    return fd;
}

static success_is_true read_all(int peer, uint8_t *buffer, size_t length)
{
    size_t received = 0;
    while (received < length)
    {
        auto count = afp_sock_read(peer, buffer + received, length - received);
        if (count <= 0) RETURN_ERROR_AS_FALSE();
        received += static_cast<size_t>(count);
    }
    RETURN_SUCCESS_AS_TRUE();
}

// Reads one request; header receives its 16 bytes.
static success_is_true read_request(int peer, uint8_t *header)
{
    if (read_all(peer, header, 16).is_error()) RETURN_ERROR_AS_FALSE();
    uint32_t length = (uint32_t(header[8]) << 24) | (uint32_t(header[9]) << 16) |
                      (uint32_t(header[10]) << 8) | header[11];
    std::vector<uint8_t> body(length);
    return read_all(peer, body.data(), length);
}

// Accepts one connection and answers its DSIOpenSession, then holds it open.
static void answer_open_session(int listener, std::atomic<int> &accepted)
{
    int fd = static_cast<int>(accept(listener, nullptr, nullptr));
    accepted = fd;
    if (fd < 0) return;

    uint8_t request[16];
    if (read_request(fd, request).is_error()) return;

    // Reply header, then one option: server request quantum, 4 bytes.
    uint8_t reply[22] = {0};
    reply[0] = 1;
    reply[1] = request[1];
    reply[2] = request[2];
    reply[3] = request[3];
    reply[11] = 6;
    reply[17] = 4;
    reply[20] = 0x10;
    (void)!afp_sock_write(fd, reply, sizeof(reply));
}

// As answer_open_session(), then answers the login with this AFP result.
static void answer_login(int listener, std::atomic<int> &accepted, int32_t result)
{
    answer_open_session(listener, accepted);

    uint8_t request[16];
    if (accepted < 0 || read_request(accepted, request).is_error()) return;
    uint8_t reply[16] = {0};
    reply[0] = 1;
    std::memcpy(reply + 1, request + 1, 3);
    const uint32_t code = htonl(static_cast<uint32_t>(result));
    std::memcpy(reply + 4, &code, sizeof(code));
    (void)!afp_sock_write(accepted, reply, sizeof(reply));
}

// The server ends the session; returns when the client has noticed.
static void end_session(afp_server *server, int peer)
{
    uint8_t close_session[16] = {0};
    close_session[1] = 1;
    REQUIRE(afp_sock_write(peer, close_session, sizeof(close_session)) == sizeof(close_session));
    for (int tries = 0; tries < 200 && helper_in_use(server); tries++)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    REQUIRE(helper_in_use(server) == 0);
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
    helper_start_loop();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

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
    helper_start_loop();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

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

TEST_CASE("the next connect frees a server that ended its session")
{
    helper_start_loop();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

    int port = 0;
    int listener = listen_on_loopback(port);
    afp_server *ended = ended_server(listener, port);
    afp_sock_close(listener);

    CHECK(helper_connect_elsewhere(ended, port) == 0);
    CHECK(helper_still_listed(ended) == 0);
}

TEST_CASE("a server that reconnected after its session ended stays with its owner")
{
    helper_start_loop();
    std::this_thread::sleep_for(std::chrono::milliseconds(300));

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
        const int32_t user_not_authenticated = -5023;
        std::atomic<int> accepted{-1};
        std::thread responder(answer_login, listener, std::ref(accepted), user_not_authenticated);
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
