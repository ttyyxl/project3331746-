#ifndef LITHEOS_B_PIPE_H
#define LITHEOS_B_PIPE_H
#include <uapi/abi.h>
#include <stdbool.h>
#define PIPE_CAP 512
struct pipe;
struct file;
int pipe_create(struct file **read_end, struct file **write_end);
/* Creates one read and one write endpoint. The caller must retain its
 * endpoint through I/O. Only final endpoint puts call pipe_end_close.
 * File ownership and pipe_create(file**,file**) belong in the adapter. */
int pipe_core_create(struct pipe **out);
ssize_t pipe_read(struct pipe *, void *, size_t);
ssize_t pipe_write(struct pipe *, const void *, size_t);
void pipe_end_close(struct pipe *, bool write_end);
#endif
