#include "AFPTestClient.h"
#include "midlevel.h"

static struct afp_volume volume;

int helper_mount(int port)
{
	if (helper_mount_volume(port,&volume)!=0) return -1;
	volume.server->rx_quantum=volume.server->tx_quantum=1024;
	volume.extra_flags=VOLUME_EXTRA_FLAGS_NO_LOCKING|
		VOLUME_EXTRA_FLAGS_SHOW_APPLEDOUBLE;
	return 0;
}

void helper_unmount(void)
{
	helper_unmount_volume(&volume);
}

/* The handle starts out set, as an open that fails has to clear it. */
int helper_open(const char * path, int flags, void ** handle)
{
	struct afp_file_info * file=(struct afp_file_info *) 1;
	int ret=ml_open(&volume,path,flags,&file);

	*handle=file;
	return ret;
}

int helper_close(const char * path, void * handle)
{
	return ml_close(&volume,path,handle);
}

int helper_truncate(const char * path)
{
	return ml_truncate(&volume,path,0);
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

int helper_listed_forks(void)
{
	struct afp_file_info * file;
	int count=0;

	for (file=volume.open_forks; file; file=file->largelist_next) count++;
	return count;
}
