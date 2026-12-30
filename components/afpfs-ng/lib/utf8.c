/*
 *  utf8.c
 *
 *  UTF-8, one character at a time.
 */

#include "utf8.h"

int afp_utf8_decode(const char * src, uint32_t * code)
{
	/* Smallest code for each length; less is an overlong form, which could
	 * hide a '/' or a '.'. */
	static const uint32_t smallest[5]={0,0,0x80,0x800,0x10000};
	const unsigned char * bytes=(const unsigned char *) src;
	uint32_t value;
	int len, pos;

	if (bytes[0]<0x80) { len=1; value=bytes[0]; }
	else if ((bytes[0]&0xE0)==0xC0) { len=2; value=bytes[0]&0x1F; }
	else if ((bytes[0]&0xF0)==0xE0) { len=3; value=bytes[0]&0x0F; }
	else if ((bytes[0]&0xF8)==0xF0) { len=4; value=bytes[0]&0x07; }
	else return 0;

	for (pos=1;pos<len;pos++) {
		if ((bytes[pos]&0xC0)!=0x80) return 0;
		value=(value<<6)|(bytes[pos]&0x3F);
	}
	if (value<smallest[len] || value>0x10FFFF) return 0;
	if (value>=0xD800 && value<=0xDFFF) return 0;

	*code=value;
	return len;
}

int afp_utf8_encode(uint32_t code, char * dest)
{
	if (code<0x80) {
		dest[0]=(char) code;
		return 1;
	}
	if (code<0x800) {
		dest[0]=(char) (0xC0|(code>>6));
		dest[1]=(char) (0x80|(code&0x3F));
		return 2;
	}
	dest[0]=(char) (0xE0|(code>>12));
	dest[1]=(char) (0x80|((code>>6)&0x3F));
	dest[2]=(char) (0x80|(code&0x3F));
	return 3;
}
