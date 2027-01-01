/*
 *  reply_block.c
 *
 *  Copyright (C) 2006 Alex deVries
 *
 */

#include <string.h>
#include "dsi.h"
#include "afp.h"
#include "utils.h"
#include "afp_internal.h"


/* FIXME: should do bounds checking */
int parse_reply_block(struct afp_server *server, char * buf, 
	unsigned int size, unsigned char isdir, unsigned int filebitmap, 
	unsigned int dirbitmap, 
	struct afp_file_info * filecur) 
{

	unsigned short bitmap;
	char * p2;

	memset(filecur,0,sizeof(struct afp_file_info));

	filecur->isdir=isdir;
	p2=buf;

	if (isdir) bitmap=dirbitmap ; 
		else bitmap=filebitmap;

	if (bitmap & kFPAttributeBit) {
		filecur->attributes=read_be16(p2);
		p2+=2;
	}
	if (bitmap & kFPParentDirIDBit) {
		filecur->did=read_be32(p2);
		p2+=4;
	}
	if (bitmap & kFPCreateDateBit) {
		filecur->creation_date=AD_DATE_TO_UNIX(read_be32(p2));
		p2+=4;
	}
	if (bitmap & kFPModDateBit) {
		filecur->modification_date=AD_DATE_TO_UNIX(read_be32(p2));
		p2+=4;
	}
	if (bitmap & kFPBackupDateBit) {
		filecur->backup_date=AD_DATE_TO_UNIX(read_be32(p2));
		p2+=4;
	}
	if (bitmap & kFPFinderInfoBit) {
		memcpy(filecur->finderinfo,p2,32);
		p2+=32;
	}
	if (bitmap & kFPLongNameBit) {
		copy_from_pascal(filecur->name,buf+read_be16(p2),AFP_MAX_PATH);
		p2+=2;
	}
	if (bitmap & kFPShortNameBit) {
		p2+=2;
	}
	if (bitmap & kFPNodeIDBit) {
		filecur->fileid=read_be32(p2);
		p2+=4;
	}
	if (isdir) {
		if (bitmap & kFPOffspringCountBit) {
			filecur->offspring=read_be16(p2);
			p2+=2;
		}
		if (bitmap & kFPOwnerIDBit) {
			filecur->unixprivs.uid=read_be32(p2);
			p2+=4;
		}
		if (bitmap & kFPGroupIDBit) {
			filecur->unixprivs.gid=read_be32(p2);
			p2+=4;
		}
		if (bitmap & kFPAccessRightsBit) {
			filecur->accessrights=read_be32(p2);
			p2+=4;
		}
	} else {
		if (bitmap & kFPDataForkLenBit) {
			filecur->size=read_be32(p2);
			p2+=4;
		}
		if (bitmap & kFPRsrcForkLenBit) {
			filecur->resourcesize=read_be32(p2);
			p2+=4;
		}
		if (bitmap & kFPExtDataForkLenBit) {
			filecur->size=read_be64(p2);
			p2+=8;
		}
		if (bitmap & kFPLaunchLimitBit) {
			p2+=2;
		}
	}
	if (bitmap & kFPUTF8NameBit) {
		copy_from_pascal_two(filecur->name,buf+read_be16(p2)+4,
			AFP_MAX_PATH);
		p2+=2;
		p2+=4;
	}
	if (bitmap & kFPExtRsrcForkLenBit) {
			filecur->resourcesize=read_be64(p2);
			p2+=8;
	}
	if (bitmap & kFPUnixPrivsBit) {
		struct afp_unixprivs *unixpriv = (void *) p2;

		filecur->unixprivs.uid=ntohl(unixpriv->uid);
		filecur->unixprivs.gid=ntohl(unixpriv->gid);
		filecur->unixprivs.permissions=ntohl(unixpriv->permissions);
		filecur->unixprivs.ua_permissions=ntohl(unixpriv->ua_permissions);
		p2+=sizeof(*unixpriv);
	}
		
	return 0;
}

