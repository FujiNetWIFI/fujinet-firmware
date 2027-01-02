#include <stdlib.h>
#include <string.h>

#include "AFPTestClient.h"
#include "afp_protocol.h"
#include "afp_replies.h"

unsigned long long helper_file_field(char * block, int is_folder, unsigned int bitmap)
{
	struct afp_file_info file;

	parse_reply_block(NULL,block,8,is_folder,bitmap,bitmap,&file);
	if (bitmap==kFPAttributeBit) return file.attributes;
	if (bitmap==kFPParentDirIDBit) return file.did;
	if (bitmap==kFPCreateDateBit) return file.creation_date;
	if (bitmap==kFPModDateBit) return file.modification_date;
	if (bitmap==kFPBackupDateBit) return file.backup_date;
	if (bitmap==kFPNodeIDBit) return file.fileid;
	if (bitmap==kFPExtRsrcForkLenBit) return file.resourcesize;
	if (is_folder) {
		if (bitmap==kFPOffspringCountBit) return file.offspring;
		if (bitmap==kFPOwnerIDBit) return file.unixprivs.uid;
		if (bitmap==kFPGroupIDBit) return file.unixprivs.gid;
		return file.accessrights;
	}
	if (bitmap==kFPRsrcForkLenBit) return file.resourcesize;
	return file.size;
}

void helper_file_name(char * block, unsigned int bitmap, char * name, size_t name_len)
{
	struct afp_file_info file;

	parse_reply_block(NULL,block,0,0,bitmap,0,&file);
	strncpy(name,file.name,name_len-1);
	name[name_len-1]='\0';
}

unsigned long long helper_volume_field(char * reply, unsigned int size, unsigned int bitmap)
{
	struct afp_volume volume;

	memset(&volume,0,sizeof(volume));
	afp_getvolparms_reply(NULL,reply,size,&volume);
	if (bitmap==kFPVolAttributeBit) return volume.attributes;
	if (bitmap==kFPVolSignatureBit) return volume.signature;
	if (bitmap==kFPVolCreateDateBit) return volume.creation_date;
	if (bitmap==kFPVolModDateBit) return volume.modification_date;
	if (bitmap==kFPVolBackupDateBit) return volume.backup_date;
	if (bitmap==kFPVolIDBit) return volume.volid;
	if (bitmap==kFPVolBlockSizeBit) return volume.stat.f_bsize;
	if (bitmap & (kFPVolBytesTotalBit|kFPVolExtBytesTotalBit)) return volume.stat.f_blocks;
	return volume.stat.f_bfree;
}

long long helper_server_time(char * reply, unsigned int size)
{
	struct afp_server server;

	memset(&server,0,sizeof(server));
	afp_getsrvrparms_reply(&server,reply,size,NULL);
	free(server.volumes);
	return server.connect_time;
}

/* Sets the attributes and the three dates, which are in seconds since 2000. */
int helper_set_parms(int port, const char * name)
{
	const unsigned int start_of_2000=946684800;
	struct afp_file_info file;
	struct afp_volume volume;
	int ret;

	if (helper_mount_volume(port,&volume)!=0) return -1;
	memset(&file,0,sizeof(file));
	file.attributes=0x0102;
	file.creation_date=start_of_2000+0x03040506;
	file.modification_date=start_of_2000+0x0708090a;
	file.backup_date=start_of_2000+0x0b0c0d0e;
	ret=afp_setfiledirparms(&volume,2,name,
		kFPAttributeBit|kFPCreateDateBit|kFPModDateBit|kFPBackupDateBit,&file);
	helper_unmount_volume(&volume);
	return ret;
}
