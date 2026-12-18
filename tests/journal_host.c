/* 宿主专项：两个独立调用者竞争、事务耗尽、四处屏障失败分流。 */
#include <assert.h>
#include <pthread.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/journal.c"

static _Thread_local struct proc task;
static unsigned fences, fail_at, writes, fail_read;
static jmp_buf stopped;
static uint8_t disk[32][FS_BLOCK_SIZE];

struct proc *proc_current(void) { return &task; }
void bcache_invalidate(uint32_t bno) { (void)bno; }
int block_read(blkno_t n, void *dst) {
    assert(n < 32);
    if (n == fail_read) return -EIO;
    memcpy(dst, disk[n], FS_BLOCK_SIZE);
    return 0;
}
int block_write_ctx(blkno_t n, const void *p, enum trace_write_phase phase, uint64_t id) {
    assert(n < 32 && phase != TRACE_PHASE_NONE && id);
    writes++;
    memcpy(disk[n], p, FS_BLOCK_SIZE);
    return 0;
}
int storage_fence(void) { return ++fences == fail_at ? -EIO : 0; }
_Noreturn void panic(const char *msg) {
    assert(strstr(msg, "IO_UNCERTAIN"));
    longjmp(stopped, 1);
}

static void *contender(void *arg) {
    (void)arg;
    assert(!journal_accessible());
    assert(journal_begin(2) == -EBUSY);
    assert(journal_replay() == -EBUSY);
    return NULL;
}

static void fault(unsigned index) {
    memset(disk, 0, sizeof disk);
    fences = 0;
    fail_at = index;
    assert(!journal_begin(3));
    uint8_t data[512] = { 9 };
    assert(!journal_log(22, data));
    if (setjmp(stopped) == 0) {
        int result = journal_commit();
        assert(index == 1 && result == -EIO);
        journal_abort(result);
        assert(!disk[2][0] && !disk[22][0]);
    } else {
        assert(index > 1 && fences == index);
        assert((disk[2][0] != 0) == (index < 4));
        assert((disk[22][0] == 9) == (index >= 3));
        /* 仅测试进程模拟重新启动，生产路径停机。 */
        release();
        fail_at = 0;
        assert(!journal_replay() && disk[22][0] == 9 && !disk[2][0]);
    }
}

/* 重算两层校验和，确保拒绝原因来自第二个目标本身。 */
static void reject_bad_target(void) {
    uint8_t data[FS_BLOCK_SIZE] = { 37 };
    static uint8_t before[sizeof disk];
    uint8_t *desc = disk[FS_LOG_DESC_BLK];
    uint8_t *commit = disk[FS_LOG_COMMIT_BLK];
    fail_at = 0;
    assert(!journal_begin(6));
    assert(!journal_log(20, data) && !journal_log(21, data));
    assert(!publish());
    release();
    const uint32_t targets[] = { 20, FS_INODE_START - 1, FS_TOTAL_BLOCKS, 21 };
    for (unsigned i = 0; i < sizeof targets / sizeof targets[0]; i++) {
        wr_le32(desc + 40, targets[i]);
        wr_le32(desc + 20, 0);
        uint32_t crc = j_crc32(desc, FS_BLOCK_SIZE);
        wr_le32(desc + 20, crc);
        wr_le32(commit + 20, crc);
        wr_le32(commit + 24, 0);
        wr_le32(commit + 24, j_crc32(commit, FS_BLOCK_SIZE));
        memcpy(before, disk, sizeof disk);
        fail_read = targets[i] == 21 ? FS_LOG_PAYLOAD_BLK + 1 : 0;
        writes = 0;
        assert(journal_replay() == (fail_read ? -EIO : -ECORRUPT));
        assert(!writes && !memcmp(before, disk, sizeof disk));
        assert(journal_begin(7) == -EIO && !journal_active());
    }
    fail_read = 0;
    assert(!journal_replay() && writes == 3);
    assert(disk[20][0] == 37 && disk[21][0] == 37);
    puts("重复目标、保留区、越界及第二后像读失败零写入，恢复重试通过");
}

int main(void) {
    pthread_t other;
    assert(!journal_begin(1));
    assert(!pthread_create(&other, NULL, contender, NULL));
    assert(!pthread_join(other, NULL));
    assert(tx.txn_id == 1 && tx.active);
    struct buf b = { .bno = 21, .valid = 1, .data = { 7 } };
    journal_touch(&b);
    b.data[0] = 8;
    journal_touch(&b);
    assert(!journal_log(b.bno, b.data) && tx.count == 1 && journal_pinned(&b));
    assert(undo[0].before[0] == 7 && image[0][0] == 8);
    journal_abort(-EBUSY);
    assert(!journal_pinned(&b) && b.data[0] == 7 && !b.dirty && b.valid);
    assert(!journal_begin(2) && tx.txn_id == 2);
    for (int i = 0; i < FS_LOG_CAPACITY; i++)
        assert(!journal_log(20 + i, b.data));
    assert(journal_log(36, b.data) == -ELOGFULL);
    journal_abort(-ELOGFULL);
    for (unsigned i = 1; i <= 4; i++) fault(i);
    reject_bad_target();
    last_id = UINT64_MAX - 1;
    assert(!journal_begin(4) && tx.txn_id == UINT64_MAX);
    journal_abort(-EINVAL);
    assert(journal_begin(5) == -EOVERFLOW && !journal_active());
    puts("竞争、前像、去重、容量、取消、屏障错误与溢出检查通过");
}
