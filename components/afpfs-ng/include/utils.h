#ifndef __UTILS_H_
#define __UTILS_H_
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#include "afp.h"

#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define hton64(x)       (x)
#define ntoh64(x)       (x)
#else /* __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__ */
#define hton64(x)       ((uint64_t) (htonl((((unsigned long long)(x)) >> 32) & 0xffffffffLL)) | \
                         (uint64_t) ((htonl((unsigned long long)(x)) & 0xffffffffLL) << 32))
#define ntoh64(x)       (hton64(x))
#endif /* __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__ */

/* A field of a message can sit at any address, and some processors stop at a
 * misaligned access.  These go through memcpy(), which works at all of them. */
static inline uint16_t read_be16(const void * from)
{
	uint16_t value;
	memcpy(&value,from,sizeof(value));
	return ntohs(value);
}

static inline uint32_t read_be32(const void * from)
{
	uint32_t value;
	memcpy(&value,from,sizeof(value));
	return ntohl(value);
}

static inline uint64_t read_be64(const void * from)
{
	return ((uint64_t)read_be32(from)<<32) | read_be32((const char *)from+4);
}

static inline void write_be16(void * dest, uint16_t value)
{
	value=htons(value);
	memcpy(dest,&value,sizeof(value));
}

static inline void write_be32(void * dest, uint32_t value)
{
	value=htonl(value);
	memcpy(dest,&value,sizeof(value));
}

#define min(a,b) (((a)<(b)) ? (a) : (b))
#define max(a,b) (((a)>(b)) ? (a) : (b))



unsigned char unixpath_to_afppath(
        struct afp_server * server,
        char * buf);

unsigned char sizeof_path_header(struct afp_server * server);



unsigned char copy_from_pascal(char *dest, char *pascal,unsigned int max_len) ;
unsigned short copy_from_pascal_two(char *dest, char *pascal,unsigned int max_len);

unsigned char copy_to_pascal(char *dest, const char *src);
unsigned short copy_to_pascal_two(char *dest, const char *src);

void copy_path(struct afp_server * server, char * dest, const char * pathname, unsigned char len);


char * create_path(struct afp_server * server, char * pathname, unsigned short * len);


int invalid_filename(struct afp_server * server, const char * filename);

#endif
