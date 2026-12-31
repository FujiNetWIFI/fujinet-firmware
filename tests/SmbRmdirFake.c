// libsmb2's smb2_rmdir_async(), with its requests caught before they are sent.
#include "SmbRmdirFake.h"

// libsmb2.c is compiled here, so that only its own requests are caught
#define smb2_queue_pdu catch_pdu
#include "libsmb2.c"

static struct smb2_context *smb2;
static struct smb2_pdu *waiting;
static int calls;
static int result;

static const smb2_file_id opened = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};

void catch_pdu(struct smb2_context *context, struct smb2_pdu *pdu)
{
    waiting = pdu;
}

static void done(struct smb2_context *context, int status, void *command_data,
                 void *private_data)
{
    calls++;
    result = status;
}

void smb_rmdir_start(void)
{
    calls = 0;
    result = 0;
    smb2 = smb2_init_context();
    smb2_rmdir_async(smb2, "folder", done, NULL);
}

void smb_rmdir_finish(void)
{
    if (waiting != NULL)
        smb_rmdir_answer(SMB2_STATUS_CANCELLED);
    smb2_destroy_context(smb2);
}

int smb_rmdir_command(void)
{
    return waiting != NULL ? waiting->header.command : -1;
}

uint32_t smb_rmdir_create_options(void)
{
    uint32_t options;
    smb2_get_uint32(&waiting->out.iov[1], 40, &options);
    return options;
}

int smb_rmdir_deletes(void)
{
    const uint8_t *request = waiting->out.iov[1].buf;
    return request[2] == SMB2_0_INFO_FILE && request[3] == SMB2_FILE_DISPOSITION_INFORMATION &&
           memcmp(request + 16, opened, sizeof(opened)) == 0 &&
           waiting->out.iov[2].buf[0] == 1;
}

void smb_rmdir_answer(uint32_t status)
{
    struct smb2_pdu *pdu = waiting;
    struct smb2_create_reply reply = {0};

    memcpy(reply.file_id, opened, sizeof(opened));
    waiting = NULL;
    pdu->cb(smb2, status, &reply, pdu->cb_data);
    smb2_free_pdu(smb2, pdu);
}

int smb_rmdir_calls(void) { return calls; }
int smb_rmdir_result(void) { return result; }
