// The real libnfs.c, with the NFSv3 read underneath it answered from memory.
#include "NfsReadPositionFake.h"

#define nfs3_pread_async_internal fake_nfs3_pread
#include "libnfs.c"

static struct nfs_context context;
static struct nfs_context_internal internals;
static struct nfsfh file;
static size_t size;
static int result;

// As nfs3_pread_mcb() in nfs_v3.c leaves the position
int fake_nfs3_pread(struct nfs_context *nfs, struct nfsfh *nfsfh, void *buf, size_t count,
                    uint64_t offset, nfs_cb cb, void *private_data, int update_pos)
{
    if (offset >= size)
        count = 0;
    else if (count > size - offset)
        count = size - offset;
    if (update_pos)
        nfsfh->offset = offset + count;
    cb((int)count, nfs, NULL, private_data);
    return 0;
}

static void done(int status, struct nfs_context *nfs, const void *data, void *private_data)
{
    result = status;
}

void nfs_fake_open(size_t file_size, size_t read_max)
{
    size = file_size;
    file.offset = 0;
    internals.version = NFS_V3;
    internals.readmax = read_max;
    context.nfsi = &internals;
}

int nfs_fake_read(size_t count)
{
    return nfs_read_async(&context, &file, NULL, count, done, NULL) == 0 ? result : -1;
}

int nfs_fake_pread(size_t count, uint64_t offset)
{
    return nfs_pread_async(&context, &file, NULL, count, offset, done, NULL) == 0 ? result : -1;
}

uint64_t nfs_fake_position(void)
{
    return file.offset;
}
