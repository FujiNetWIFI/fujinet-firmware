#include <stdio.h>
#include <stdlib.h>

#include "AFPTestClient.h"
#include "lowlevel.h"

/* Lists the root of a server at this port that speaks AFP 2.2.  Copies the
 * first name. */
int helper_first_name(int port, int encoding, char * name, size_t name_len)
{
	static struct afp_versions version={"AFP2.2",22};
	struct afp_file_info * files=NULL, * next;
	struct afp_volume volume;
	int ret;

	if (helper_mount_volume(port,&volume)!=0) return -1;
	volume.server->using_version=&version;
	volume.server->path_encoding=encoding;

	ret=ll_readdir(&volume,"/",&files,0);
	if (files) snprintf(name,name_len,"%s",files->name);
	for (;files;files=next) {
		next=files->next;
		free(files);
	}
	helper_unmount_volume(&volume);
	return ret;
}
