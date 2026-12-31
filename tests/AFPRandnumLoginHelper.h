#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RANDNUM_LEN 8

/* The server side of a Randnum login. */
struct randnum_server
{
    uint8_t challenge[RANDNUM_LEN];
    uint8_t proof_key[RANDNUM_LEN]; /* DES key it proves itself with, 2-way only */
    int verdict;                    /* its answer to the client's proof */

    char method[32];
    char username[32];
    uint16_t session;
    uint8_t answer[RANDNUM_LEN]; /* the client's encrypted challenge */
    unsigned int reply_len;
};

/* Log in with the method of this UAM bitmap; returns the AFP result code. */
int randnum_login_once(struct randnum_server *server, unsigned int method,
                       const char *username, const char *password);

#ifdef __cplusplus
}
#endif
