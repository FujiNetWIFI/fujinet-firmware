
/*
 *  codepage.c
 *
 *  Copyright (C) 2007 Alex deVries
 *
 *  These routines handle code page conversions.
 *
 *  UTF-8 names, and MacRoman long names for servers without them.
 *
 */


#include <string.h>
#include <stdlib.h>
#include "afp_protocol.h"
#include "utils.h"
#include "unicode.h"
#include "macroman.h"
#include "utf8.h"

int convert_utf8dec_to_utf8pre(const char *src, int src_len,
	char * dest, int dest_len);
int convert_utf8pre_to_utf8dec(const char * src, int src_len, 
	char * dest, int dest_len);

/* 
 * convert_path_to_unix()
 *
 * This converts an AFP-generated path to Unix's UTF8.  This function
 * does the appropriate encoding lookup.
 */

int convert_path_to_unix(char encoding, char * dest, 
	char * src, int dest_len)
{

	memset(dest,0,dest_len);

	switch (encoding) {
	case kFPUTF8Name:
		return convert_utf8dec_to_utf8pre(src, strlen(src), dest, dest_len);
	case kFPLongName:
		return afp_macroman_to_utf8(src,dest,dest_len);
	/* This is where you would put support for other codepages. */
	default:
		return -1;
	}
	return 0;
}

/* 
 * convert_path_to_afp()
 *
 * Given a null terminated source, converts the path to an AFP path
 * given the encoding.
 */

int convert_path_to_afp(char encoding, char * dest, 
	char * src, int dest_len)
{
	memset(dest,0,dest_len);

	switch (encoding) {
	case kFPUTF8Name: 
		convert_utf8pre_to_utf8dec(src, strlen(src), dest,dest_len);
		break;
	case kFPLongName:
		/* Refused rather than guessed, so a path never names another file. */
		return afp_utf8_to_macroman(src,dest,dest_len);
	/* This is where you would put support for other codepages. */
	default:
		return -1;
	}
	return 0;
}

/* convert_utf8dec_to_utf8pre()
 *
 * Conversion for text from Decomposed UTF8 used in AFP to Precomposed
 * UTF8 used elsewhere.  What cannot be composed is copied as it is, so the
 * name still finds the file.  Returns 0, or -1 if dest was too small.
 *
 */

/* This is for converting *from* UTF-8-MAC */

int convert_utf8dec_to_utf8pre(const char *src, int src_len,
	char * dest, int dest_len)
{
	const char * end=src+src_len;
	char composed[AFP_UTF8_MAX];
	uint32_t code, last=0;	/* the character at dest+start, 0 if none */
	int start=0, used=0;
	int len, both, from_len;
	const char * from;

	while (src<end) {
		len=afp_utf8_decode(src,&code);
		from=src;
		from_len=len ? len : 1;
		src+=from_len;

		if (len==0 || code>0xFFFF) {
			last=0;
		} else {
			both=last ? UCS2precompose(last,code) : -1;
			if (both!=-1) {
				from=composed;
				from_len=afp_utf8_encode(both,composed);
				last=both;
				used=start;
			} else {
				last=code;
				start=used;
			}
		}

		if (used+from_len>=dest_len) {
			dest[used]='\0';
			return -1;
		}
		memcpy(dest+used,from,from_len);
		used+=from_len;
	}
	dest[used]='\0';
	return 0;
}

/* convert_utf8pre_to_utf8dec()
 *
 * Conversion for text from Precomposed UTF8 to Decomposed UTF8.
 *
 * This is a sample conversion.  The only translation it does is on one 
 * sequence of characters (0xc3 0xa4 becomes 0x61 0xcc 0x88).
 *
 * Fix this.
 */

int convert_utf8pre_to_utf8dec(const char * src, int src_len, 
	char * dest, int dest_len)
{
	int i, j=0;
	for (i=0;i<src_len && j < dest_len; i++) {
		if (((src[i] & 0xff)==0xc3) && ((src[i+1] & 0xff)==0xa4)) {
			dest[j]=0x61;
			j++;
			dest[j]=0xcc;
			j++;
			dest[j]=0x88;
			i++;
		} else 
			dest[j]=src[i];
		j++;

	}
	return j;
}

