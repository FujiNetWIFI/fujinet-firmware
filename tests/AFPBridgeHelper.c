#include "AFPTestClient.h"

static struct afp_volume volume;
static struct afp_file_info file = {.forkid = 7};

struct afp_volume *helper_mount(int port)
{
    if (helper_mount_volume(port, &volume) != 0)
        return NULL;
    volume.server->rx_quantum = 1024;
    return &volume;
}

void helper_unmount(void) { helper_unmount_volume(&volume); }

/* A file that counts as open. */
struct afp_file_info *helper_file(void) { return &file; }
