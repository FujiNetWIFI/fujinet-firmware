#ifndef SMBCLOSEFAKE_H
#define SMBCLOSEFAKE_H

#ifdef __cplusplus
extern "C" {
#endif

// smb2_close() on a connection where the reply arrives or not, and which then fails or not
int smb_close_run(int reply, int fails);

int smb_close_is_queued(void);
int smb_close_data_is_live(void);
int smb_close_frees(void);

// What smb2_destroy_context() does with a request that is still queued
void smb_close_cancel_queued(void);

// Frees the data for real, once nothing can call back
void smb_close_release(void);

#ifdef __cplusplus
}
#endif

#endif
