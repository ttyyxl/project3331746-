#include <kernel/trace.h>
#include <kernel/trace_codec.h>
#include <kernel/arch.h>
#include <kernel/panic.h>
#include <kernel/uart.h>

static char run[64], boot[64];
static char encoded[685];
static uint64_t seq, writes, fences;
static int active;
static int emitting;
/* Single hart, no scheduling in an event. Disable IRQs for the whole record,
 * including shared encoder use. No device/FS/file spinlock may be held.
 * IRQ handlers must never emit trace or ordinary UART logs. */
static uint64_t enter_event(void)
{
    uint64_t flags = arch_irq_save();
    if (emitting) panic("trace recursive emission");
    emitting = 1;
    return flags;
}
static void leave_event(uint64_t flags)
{
    emitting = 0;
    arch_irq_restore(flags);
}

static void irqs_off(void)
{
    uint64_t status;
#ifdef TRACE_HOST_TEST
    extern uint64_t trace_test_status(void);
    status = trace_test_status();
#else
    __asm__ volatile("csrr %0, sstatus" : "=r"(status));
#endif
    if (status & ARCH_SSTATUS_SIE)
        panic("trace requires SIE off");
}

static void identifier(char *dst, const char *src)
{
    if (!src)
        panic("trace missing identifier");
    unsigned i;
    for (i = 0; src[i]; ++i) {
        unsigned char c = (unsigned char)src[i];
        if (i >= 63 || !((c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '_' || c == '-' || c == '.'))
            panic("invalid trace identifier");
        dst[i] = (char)c;
    }
    if (i == 0)
        panic("empty trace identifier");
    dst[i] = 0;
}

static void number(uint64_t value)
{
    char digits[20];
    unsigned count = 0;
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (count)
        uart_putc(digits[--count]);
}

static void increment(uint64_t *value)
{
    if (*value == UINT64_MAX)
        panic("trace counter overflow");
    ++*value;
}

static void prefix(const char *event)
{
    irqs_off();
    if (!active)
        panic("trace outside active session");
    increment(&seq);
    uart_puts("@@LITHE1 {\"schema\":1,\"run_id\":\"");
    uart_puts(run);
    uart_puts("\",\"boot_id\":\"");
    uart_puts(boot);
    uart_puts("\",\"seq\":");
    number(seq);
    uart_puts(",\"event\":\"");
    uart_puts(event);
    uart_putc('"');
}

static void internal_trace_begin(const char *run_id, const char *boot_id,
                 const char *git_commit, uint32_t disk_version)
{
    irqs_off();
    if (active || seq)
        panic("trace session already used");
    char commit[64];
    identifier(run, run_id);
    identifier(boot, boot_id);
    identifier(commit, git_commit);
    active = 1;
    prefix("BOOT");
    uart_puts(",\"git_commit\":\"");
    uart_puts(commit);
    uart_puts("\",\"disk_version\":");
    number(disk_version);
    uart_puts(",\"profile\":\"model-ordered-512\",\"trace_version\":1}\n");
}


static const char *phase_name(enum trace_write_phase phase)
{
    switch (phase) {
    case TRACE_PHASE_NONE: return "NONE";
    case TRACE_PHASE_LOG_PAYLOAD: return "LOG_PAYLOAD";
    case TRACE_PHASE_LOG_DESC: return "LOG_DESC";
    case TRACE_PHASE_LOG_COMMIT: return "LOG_COMMIT";
    case TRACE_PHASE_HOME_INSTALL: return "HOME_INSTALL";
    case TRACE_PHASE_LOG_CLEAR: return "LOG_CLEAR";
    case TRACE_PHASE_DIRECT_HOME: return "DIRECT_HOME";
    case TRACE_PHASE_RECOVERY_HOME: return "RECOVERY_HOME";
    case TRACE_PHASE_RECOVERY_CLEAR: return "RECOVERY_CLEAR";
    default: panic("invalid write phase");
    }
}

static void internal_trace_write_ok(uint64_t block, const uint8_t *snapshot,
                                    const char *phase, uint64_t txn_id)
{
    irqs_off();
    if (!snapshot)
        panic("trace missing snapshot");
    trace_encode_sector(snapshot, encoded);
    uint32_t crc = trace_sector_crc32(snapshot);
    increment(&writes);
    prefix("WRITE_OK");
    uart_puts(",\"write_index\":");
    number(writes);
    uart_puts(",\"block\":");
    number(block);
    uart_puts(",\"length\":512,\"data_b64\":\"");
    uart_puts(encoded);
    uart_puts("\",\"data_crc32\":\"");
    static const char hex[] = "0123456789abcdef";
    for (int shift = 28; shift >= 0; shift -= 4)
        uart_putc(hex[(crc >> shift) & 15]);
    uart_puts("\",\"phase\":\"");
    uart_puts(phase);
    uart_puts("\",\"txn_id\":"); number(txn_id);
    uart_puts("}\n");
}

static void internal_trace_write_error(uint64_t block, int error,
                                       const char *phase, uint64_t txn_id)
{
    prefix("WRITE_ERROR");
    uart_puts(",\"block\":");
    number(block);
    uart_puts(",\"errno\":");
    /* Driver passes negative errno; emit its positive magnitude. */
    if (error >= 0)
        panic("trace invalid write error");
    number((uint64_t)(-(int64_t)error));
    uart_puts(",\"phase\":\"");
    uart_puts(phase);
    uart_puts("\",\"txn_id\":"); number(txn_id);
    uart_puts("}\n");
}

static void internal_trace_model_fence(void)
{
    increment(&fences);
    prefix("MODEL_FENCE");
    uart_puts(",\"fence_index\":");
    number(fences);
    uart_puts(",\"after_write_index\":");
    number(writes);
    uart_puts("}\n");
}

static void internal_trace_end(void)
{
    prefix("TRACE_END");
    uart_puts(",\"success_write_count\":");
    number(writes);
    uart_puts(",\"event_count\":");
    number(seq); /* Includes this TRACE_END event. */
    uart_puts("}\n");
    active = 0;
}

void trace_begin(const char *run_id, const char *boot_id, const char *git_commit, uint32_t disk_version)
{
    uint64_t flags = enter_event();
    internal_trace_begin(run_id, boot_id, git_commit, disk_version);
    leave_event(flags);
}

void trace_write_ok(uint64_t block, const uint8_t *snapshot)
{
    uint64_t flags = enter_event();
    internal_trace_write_ok(block, snapshot, "NONE", 0);
    leave_event(flags);
}

void trace_write_error(uint64_t block, int error)
{
    uint64_t flags = enter_event();
    internal_trace_write_error(block, error, "NONE", 0);
    leave_event(flags);
}

void trace_model_fence(void)
{
    uint64_t flags = enter_event();
    internal_trace_model_fence();
    leave_event(flags);
}

void trace_end(void)
{
    uint64_t flags = enter_event();
    internal_trace_end();
    leave_event(flags);
}

uint64_t trace_write_count(void)
{
    uint64_t flags = arch_irq_save();
    uint64_t value = writes;
    arch_irq_restore(flags);
    return value;
}
/* Caller strings are borrowed for the duration of this call only. */
static int valid_text(const char *s, unsigned cap)
{
    if (!s) return 0;
    for (unsigned i = 0; i <= cap; ++i) {
        unsigned char c = (unsigned char)s[i];
        if (!c) return 1;
        if (i == cap || c < 32 || c > 126) return 0;
    }
    return 0;
}
static void quoted(const char *s)
{
    uart_putc('"');
    while (*s) {
        if (*s == '"' || *s == '\\') uart_putc('\\');
        uart_putc(*s++);
    }
    uart_putc('"');
}
void trace_op_begin(uint64_t op_id, const char *op,
                    const char *path, uint64_t length)
{
    uint64_t flags = enter_event();
    if (!op_id || !valid_text(op, 27) || !op[0] ||
        !valid_text(path, 127)) panic("invalid OP_BEGIN fields");
    prefix("OP_BEGIN");
    uart_puts(",\"op_id\":"); number(op_id);
    uart_puts(",\"op\":"); quoted(op);
    uart_puts(",\"path\":"); quoted(path);
    uart_puts(",\"length\":"); number(length);
    uart_puts("}\n");
    leave_event(flags);
}
void trace_op_end(uint64_t op_id, int64_t result)
{
    uint64_t flags = enter_event();
    if (!op_id) panic("invalid OP_END id");
    prefix("OP_END");
    uart_puts(",\"op_id\":"); number(op_id);
    uart_puts(",\"return_value\":");
    if (result < 0) {
        uart_putc('-'); number((uint64_t)(-(result + 1)) + 1);
    } else number((uint64_t)result);
    uart_puts(",\"after_write_index\":"); number(writes);
    uart_puts("}\n");
    leave_event(flags);
}

/* Observation only: C owns transaction/recovery state and call ordering. */
static void signed_number(int64_t value)
{
    if (value < 0) {
        uart_putc('-');
        number((uint64_t)(-(value + 1)) + 1);
    } else number((uint64_t)value);
}
void trace_tx_begin(uint64_t txn_id, uint64_t reserve, uint64_t op_id)
{
    uint64_t flags = enter_event();
    if (!txn_id || !op_id || reserve == 0 || reserve > 16)
        panic("invalid TX_BEGIN fields");
    prefix("TX_BEGIN");
    uart_puts(",\"txn_id\":"); number(txn_id);
    uart_puts(",\"reserve\":"); number(reserve);
    uart_puts(",\"op_id\":"); number(op_id);
    uart_puts("}\n");
    leave_event(flags);
}
static void tx_boundary(const char *event, uint64_t txn_id)
{
    uint64_t flags = enter_event();
    if (!txn_id) panic("invalid transaction id");
    prefix(event);
    uart_puts(",\"txn_id\":"); number(txn_id);
    uart_puts(",\"after_write_index\":"); number(writes);
    uart_puts("}\n");
    leave_event(flags);
}
void trace_tx_committed(uint64_t txn_id)
{
    tx_boundary("TX_COMMITTED", txn_id);
}
void trace_tx_clean(uint64_t txn_id)
{
    tx_boundary("TX_CLEAN", txn_id);
}
void trace_tx_abort(uint64_t txn_id, int error)
{
    uint64_t flags = enter_event();
    if (!txn_id || error >= 0) panic("invalid TX_ABORT fields");
    prefix("TX_ABORT");
    uart_puts(",\"txn_id\":"); number(txn_id);
    uart_puts(",\"errno\":"); number((uint64_t)(-(int64_t)error));
    uart_puts("}\n");
    leave_event(flags);
}
void trace_recovery_begin(enum trace_commit_state state)
{
    uint64_t flags = enter_event();
    const char *value;
    switch (state) {
    case TRACE_COMMIT_EMPTY: value = "empty"; break;
    case TRACE_COMMIT_VALID: value = "valid"; break;
    case TRACE_COMMIT_INVALID: value = "invalid"; break;
    default: panic("invalid recovery commit state");
    }
    prefix("RECOVERY_BEGIN");
    uart_puts(",\"commit_state\":"); quoted(value);
    uart_puts("}\n");
    leave_event(flags);
}
void trace_recovery_end(uint64_t replayed_blocks, int result)
{
    uint64_t flags = enter_event();
    if (result > 0) panic("invalid recovery result");
    prefix("RECOVERY_END");
    uart_puts(",\"replayed_blocks\":"); number(replayed_blocks);
    uart_puts(",\"result\":"); signed_number(result);
    uart_puts(",\"after_write_index\":"); number(writes);
    uart_puts("}\n");
    leave_event(flags);
}

void trace_write_ok_ctx(uint64_t block, const uint8_t *snapshot,
                       enum trace_write_phase phase, uint64_t txn_id)
{
    uint64_t flags = enter_event();
    const char *name = phase_name(phase);
    internal_trace_write_ok(block, snapshot, name, txn_id);
    leave_event(flags);
}
void trace_write_error_ctx(uint64_t block, int error,
                          enum trace_write_phase phase, uint64_t txn_id)
{
    uint64_t flags = enter_event();
    const char *name = phase_name(phase);
    if (error >= 0) panic("invalid contextual write error");
    internal_trace_write_error(block, error, name, txn_id);
    leave_event(flags);
}
