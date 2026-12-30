/* Stands in for proto_login.c: the login requests go to a server in memory. */
#include <string.h>

#include "afp.h"
#include "afp_protocol.h"
#include "gcrypt.h"
#include "AFPRandnumLoginHelper.h"

/* The session ID 0x1234 as it goes over the wire. */
static const uint8_t wire_session_id[2] = {0x12, 0x34};

int afp_dologin(struct afp_server *server, unsigned int uam, char *username, char *passwd);

static struct randnum_server *current;

int afp_login(struct afp_server *server, char *ua_name, char *userauthinfo,
              unsigned int userauthinfo_len, struct afp_rx_buffer *rx)
{
    unsigned int name_len = (uint8_t)userauthinfo[0];

    if (name_len + 1 != userauthinfo_len || name_len >= sizeof(current->username) ||
        rx->maxsize != 2 + RANDNUM_LEN)
        return kFPParamErr;
    strncpy(current->method, ua_name, sizeof(current->method) - 1);
    memcpy(current->username, userauthinfo + 1, name_len);

    memcpy(rx->data, wire_session_id, sizeof(wire_session_id));
    memcpy(rx->data + 2, current->challenge, RANDNUM_LEN);
    return kFPAuthContinue;
}

int afp_logincont(struct afp_server *server, unsigned short id, char *userauthinfo,
                  unsigned int userauthinfo_len, struct afp_rx_buffer *rx)
{
    gcry_cipher_hd_t cipher;

    current->session = id;
    current->reply_len = userauthinfo_len;
    memcpy(current->answer, userauthinfo, RANDNUM_LEN);

    if (rx != NULL && userauthinfo_len == 2 * RANDNUM_LEN)
    {
        gcry_cipher_open(&cipher, GCRY_CIPHER_DES, GCRY_CIPHER_MODE_ECB, 0);
        gcry_cipher_setkey(cipher, current->proof_key, RANDNUM_LEN);
        gcry_cipher_encrypt(cipher, rx->data, RANDNUM_LEN, userauthinfo + RANDNUM_LEN,
                            RANDNUM_LEN);
        gcry_cipher_close(cipher);
    }
    return current->verdict;
}

int afp_changepassword(struct afp_server *server, char *ua_name, char *userauthinfo,
                       unsigned int userauthinfo_len, struct afp_rx_buffer *rx)
{
    return kFPCallNotSupported;
}

int randnum_login_once(struct randnum_server *server, unsigned int method,
                       const char *username, const char *password)
{
    current = server;
    return afp_dologin(NULL, method, (char *)username, (char *)password);
}
