#include <string.h>

#include "AFPTestClient.h"
#include "midlevel.h"

static struct afp_volume volume;

/* One request asks for at most quantum bytes. */
int helper_mount(int port, unsigned int quantum)
{
	if (helper_mount_volume(port,&volume)!=0) return -1;
	volume.server->rx_quantum=quantum;
	return 0;
}

void helper_unmount(void)
{
	helper_unmount_volume(&volume);
}

/* Reads at the start of a file that is already open. */
int helper_read(char * data, unsigned int size, int * eof)
{
	struct afp_file_info file;

	memset(&file,0,sizeof(file));
	file.forkid=7;
	return ml_read(&volume,"/file",data,size,0,&file,eof);
}
