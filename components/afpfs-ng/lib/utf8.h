#ifndef __AFP_UTF8_H_
#define __AFP_UTF8_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Longest result of afp_utf8_encode(). */
#define AFP_UTF8_MAX 3

/* Reads one character.  Returns its length in bytes, or 0 if src is not
 * valid UTF-8. */
int afp_utf8_decode(const char * src, uint32_t * code);

/* Writes one character up to U+FFFF, without a NUL.  Returns its length. */
int afp_utf8_encode(uint32_t code, char * dest);

#ifdef __cplusplus
}
#endif

#endif
