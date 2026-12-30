#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <cstdint>
#include <cstring>
#include <string>

#include "AFPRandnumLoginHelper.h"

extern "C" {
#include "afp_protocol.h"
#include "uams_def.h"
int init_uams(void);
}

// Computed with OpenSSL: the challenge under DES, keyed with the password as
// it is, and with each of its bytes shifted left one bit.
struct Password
{
    const char *text;
    uint8_t answer[RANDNUM_LEN];
    uint8_t shifted_key[RANDNUM_LEN];
    uint8_t shifted_answer[RANDNUM_LEN];
};

static const uint8_t challenge[RANDNUM_LEN] = {0x01, 0x23, 0x45, 0x67, 0x89, 0xAB, 0xCD, 0xEF};

static const Password plain_password = {
    "secret",
    {0x44, 0x6C, 0xAB, 0x55, 0xE5, 0xA1, 0xD6, 0x22},
    {0xE6, 0xCA, 0xC6, 0xE4, 0xCA, 0xE8, 0x00, 0x00},
    {0x53, 0x76, 0x5F, 0x7E, 0x8E, 0x61, 0xFB, 0x5D},
};

static const Password accented_password = {
    "p\xC3\xA4ssword",
    {0x71, 0xFC, 0xDA, 0x51, 0x25, 0x33, 0x7E, 0x77},
    {0xE0, 0x86, 0x48, 0xE6, 0xE6, 0xEE, 0xDE, 0xE4},
    {0x00, 0x3E, 0x91, 0xD3, 0x41, 0xA2, 0x03, 0x1F},
};

static void register_methods()
{
    static const int result = init_uams();
    REQUIRE(result == 0);
}

static randnum_server server_for(const Password &password)
{
    randnum_server server = {};
    std::memcpy(server.challenge, challenge, sizeof(challenge));
    std::memcpy(server.proof_key, password.shifted_key, sizeof(server.proof_key));
    server.verdict = kFPNoErr;
    return server;
}

static void check_one_way(const Password &password)
{
    randnum_server server = server_for(password);
    CHECK(randnum_login_once(&server, UAM_RANDNUMEXCHANGE, "afpuser", password.text) == kFPNoErr);
    CHECK(std::string(server.method) == "Randnum Exchange");
    CHECK(std::string(server.username) == "afpuser");
    CHECK(server.session == 0x1234);
    CHECK(server.reply_len == RANDNUM_LEN);
    CHECK(std::memcmp(server.answer, password.answer, RANDNUM_LEN) == 0);
}

static void check_two_way(const Password &password)
{
    randnum_server server = server_for(password);
    CHECK(randnum_login_once(&server, UAM_2WAYRANDNUM, "afpuser", password.text) == kFPNoErr);
    CHECK(std::string(server.method) == "2-Way Randnum Exchange");
    CHECK(server.session == 0x1234);
    CHECK(server.reply_len == 2 * RANDNUM_LEN);
    CHECK(std::memcmp(server.answer, password.shifted_answer, RANDNUM_LEN) == 0);
}

TEST_CASE("Randnum Exchange answers the challenge")
{
    register_methods();
    check_one_way(plain_password);
}

TEST_CASE("Randnum Exchange takes a password that is not ASCII")
{
    register_methods();
    check_one_way(accented_password);
}

TEST_CASE("2-Way Randnum Exchange answers the challenge and accepts the server's proof")
{
    register_methods();
    check_two_way(plain_password);
}

TEST_CASE("2-Way Randnum Exchange takes a password that is not ASCII")
{
    register_methods();
    check_two_way(accented_password);
}

TEST_CASE("2-Way Randnum Exchange refuses a server that does not know the password")
{
    register_methods();
    randnum_server server = server_for(plain_password);
    server.proof_key[0] ^= 0x10;
    CHECK(randnum_login_once(&server, UAM_2WAYRANDNUM, "afpuser", plain_password.text) == kFPUserNotAuth);
}

TEST_CASE("a refused password is reported by both methods")
{
    register_methods();
    randnum_server server = server_for(plain_password);
    server.verdict = kFPUserNotAuth;
    CHECK(randnum_login_once(&server, UAM_RANDNUMEXCHANGE, "afpuser", plain_password.text) == kFPUserNotAuth);
    CHECK(randnum_login_once(&server, UAM_2WAYRANDNUM, "afpuser", plain_password.text) == kFPUserNotAuth);
}
