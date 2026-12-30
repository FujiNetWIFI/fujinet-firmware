#include <string.h>

#include "AFPTestClient.h"
#include "midlevel.h"

static struct afp_volume volume;

/* One request writes at most quantum bytes. */
int helper_mount(int port, unsigned int quantum, int locking)
{
	if (helper_mount_volume(port,&volume)!=0) return -1;
	volume.server->tx_quantum=quantum;
	if (!locking) volume.extra_flags=VOLUME_EXTRA_FLAGS_NO_LOCKING;
	return 0;
}

void helper_unmount(void)
{
	helper_unmount_volume(&volume);
}

/* Writes at the start of a file that is already open. */
int helper_write(const char * data, unsigned int size)
{
	struct afp_file_info file;

	memset(&file,0,sizeof(file));
	file.forkid=7;
	return ml_write(&volume,"/file",data,size,0,&file,0,0);
}
