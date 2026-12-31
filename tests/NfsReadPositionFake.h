#ifndef NFSREADPOSITIONFAKE_H
#define NFSREADPOSITIONFAKE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// A file of file_size bytes on a server that reads at most read_max at a time
void nfs_fake_open(size_t file_size, size_t read_max);

// Each returns the bytes read; the file position stays where they leave it
int nfs_fake_read(size_t count);
int nfs_fake_pread(size_t count, uint64_t offset);

uint64_t nfs_fake_position(void);

#ifdef __cplusplus
}
#endif

#endif
