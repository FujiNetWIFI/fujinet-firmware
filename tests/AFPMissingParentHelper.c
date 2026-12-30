#include <string.h>

#include "AFPTestClient.h"
#include "midlevel.h"

static struct afp_volume volume;

int helper_mount(int port)
{
	int ret=helper_mount_volume(port,&volume);

	volume.extra_flags=VOLUME_EXTRA_FLAGS_VOL_SUPPORTS_UNIX|
		VOLUME_EXTRA_FLAGS_SHOW_APPLEDOUBLE;
	return ret;
}

void helper_unmount(void)
{
	helper_unmount_volume(&volume);
}

int helper_creat(const char * path)
{
	return ml_creat(&volume,path,0644);
}

int helper_unlink(const char * path)
{
	return ml_unlink(&volume,path);
}

int helper_mkdir(const char * path)
{
	return ml_mkdir(&volume,path,0755);
}

int helper_rmdir(const char * path)
{
	return ml_rmdir(&volume,path);
}

int helper_rename(const char * from, const char * dest)
{
	return ml_rename(&volume,from,dest);
}

int helper_utime(const char * path)
{
	struct utimbuf times;

	memset(&times,0,sizeof(times));
	return ml_utime(&volume,path,&times);
}

int helper_chmod(const char * path)
{
	return ml_chmod(&volume,path,0644);
}

int helper_chown(const char * path)
{
	return ml_chown(&volume,path,0,0);
}

int helper_read_link(const char * path)
{
	char target[AFP_MAX_PATH];

	return ml_readlink(&volume,path,target,sizeof(target));
}

int helper_make_link(const char * target, const char * path)
{
	return ml_symlink(&volume,target,path);
}

int helper_truncate(const char * path)
{
	return ml_truncate(&volume,path,0);
}
