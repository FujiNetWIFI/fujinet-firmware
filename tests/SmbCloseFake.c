// libsmb2's blocking calls, with the connection underneath them faked.
// The connection's own code needs a real SMB server.
#include "SmbCloseFake.h"

#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <poll.h>

#include "compat.h"
#include "smb2.h"
#include "libsmb2.h"
#include "libsmb2-raw.h"
#include "libsmb2-private.h"

static smb2_command_cb queued_cb;
static void *queued_data;
static int reply_arrives;
static int connection_fails;
static void *block; // what smb2_close() allocated
static void *live;  // the same, until smb2_close() or its callback frees it
static int frees;

static void *fake_calloc(size_t n, size_t size)
{
    live = block = calloc(n, size);
    return live;
}

// The block stays until smb_close_release(), so a late callback cannot crash the test
static void fake_free(void *p)
{
    if (p == live)
        live = NULL;
    frees++;
}

void smb_close_release(void)
{
    free(block);
    block = live = NULL;
}

static int fake_poll(struct pollfd *pfd)
{
    pfd->revents = 1;
    return 1;
}

t_socket smb2_get_fd(struct smb2_context *smb2) { return smb2->fd; }
int smb2_which_events(struct smb2_context *smb2) { return 0; }
void smb2_timeout_pdus(struct smb2_context *smb2) {}
void smb2_set_error(struct smb2_context *smb2, const char *format, ...) {}
const char *smb2_get_error(struct smb2_context *smb2) { return ""; }

int smb2_service(struct smb2_context *smb2, int revents)
{
    if (reply_arrives)
    {
        smb2_command_cb cb = queued_cb;
        queued_cb = NULL;
        cb(smb2, 0, NULL, queued_data);
    }
    return connection_fails ? -1 : 0;
}

int smb2_close_async(struct smb2_context *smb2, struct smb2fh *fh, smb2_command_cb cb, void *cb_data)
{
    queued_cb = cb;
    queued_data = cb_data;
    return 0;
}

// The other blocking calls are not under test
#define smb2_connect_share_async(...) (-1)
#define smb2_disconnect_share_async(...) (-1)
#define smb2_echo_async(...) (-1)
#define smb2_fstat_async(...) (-1)
#define smb2_fsync_async(...) (-1)
#define smb2_ftruncate_async(...) (-1)
#define smb2_mkdir_async(...) (-1)
#define smb2_open_async(...) (-1)
#define smb2_opendir_async(...) (-1)
#define smb2_pread_async(...) (-1)
#define smb2_pwrite_async(...) (-1)
#define smb2_read_async(...) (-1)
#define smb2_readlink_async(...) (-1)
#define smb2_rename_async(...) (-1)
#define smb2_rmdir_async(...) (-1)
#define smb2_stat_async(...) (-1)
#define smb2_statvfs_async(...) (-1)
#define smb2_truncate_async(...) (-1)
#define smb2_unlink_async(...) (-1)
#define smb2_write_async(...) (-1)

#define calloc fake_calloc
#define free fake_free
#define poll(pfd, count, timeout) fake_poll(pfd)
#include "sync.c" // from components/ or components_pc/, see CMakeLists.txt

int smb_close_run(int reply, int fails)
{
    static struct smb2_context smb2;
    reply_arrives = reply;
    connection_fails = fails;
    queued_cb = NULL;
    frees = 0;
    return smb2_close(&smb2, NULL);
}

int smb_close_is_queued(void) { return queued_cb != NULL; }
int smb_close_data_is_live(void) { return live != NULL; }
int smb_close_frees(void) { return frees; }

void smb_close_cancel_queued(void)
{
    static struct smb2_context smb2;
    queued_cb(&smb2, SMB2_STATUS_CANCELLED, NULL, queued_data);
    queued_cb = NULL;
}
