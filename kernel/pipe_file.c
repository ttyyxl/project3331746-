/* B/C adapter: B owns the pipe core; C owns file endpoint wrappers. */
#include <kernel/pipe.h>
#include <kernel/fs.h>
#include <uapi/errno.h>

/*
 * Atomically publish a read/write file pair. Each file object owns exactly
 * one endpoint; dup/fork only add references to that file object, so the
 * endpoint closes exactly once on its final file_put().
 */
int pipe_create(struct file **read_end, struct file **write_end)
{
    if (!read_end || !write_end || read_end == write_end) return -EINVAL;
    *read_end = 0;
    *write_end = 0;

    struct pipe *p = 0;
    int err = pipe_core_create(&p);
    if (err) return err;

    struct file *r = 0, *w = 0;
    err = file_new_pipe(p, 0, &r);
    if (!err && !r) err = -EIO;
    if (err) {
        pipe_end_close(p, false);
        pipe_end_close(p, true);
        return err;
    }
    err = file_new_pipe(p, 1, &w);
    if (!err && !w) err = -EIO;
    if (err) {
        file_put(r);          /* closes the read endpoint */
        pipe_end_close(p, true); /* close the unpublished write endpoint */
        return err;
    }

    *read_end = r;
    *write_end = w;
    return 0;
}
