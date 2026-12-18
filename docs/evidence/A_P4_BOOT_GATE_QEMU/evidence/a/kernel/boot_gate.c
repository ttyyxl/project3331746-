#include <kernel/boot_gate.h>
#include <uapi/errno.h>
static int same(const char *a, const char *b)
{
    for (unsigned i = 0; i < 64; ++i) {
        if (a[i] != b[i]) return 0;
        if (!a[i]) return 1;
    }
    return 0;
}
static int normalize(int rc) { return rc > 0 ? -EIO : rc; }
int boot_gate_run(struct boot_gate *gate, const struct boot_config *c,
                  const struct boot_gate_ops *ops)
{
    if (!gate || !c || !ops || !ops->begin || !ops->configure ||
        !ops->storage || !ops->start_init || !ops->finish) return -EINVAL;
    if (gate->attempted) return -EBUSY;
    gate->attempted = 1;
    int normal = same(c->mode, "normal");
    int workload = same(c->mode, "workload");
    int recovery = same(c->mode, "recovery-only");
    int rc = 0;
    if ((!normal && !workload && !recovery) ||
        ((!normal || c->configured) && c->configured != 1)) rc = -EINVAL;
    /* boot_config_read owns full key/value validation; this guard blocks
     * bypassing its all-five-keys rule for experiment modes. */
    if (!rc && !normal && (!c->run_id[0] || !c->boot_id[0] ||
        !c->scenario[0] || !c->journal[0])) rc = -EINVAL;
    if (!rc && same(c->scenario, "block-probe")) rc = -ENOTSUP;
    if (!rc) rc = normalize(ops->begin(c));
    if (!rc) rc = normalize(ops->configure(c));
    if (!rc) rc = normalize(ops->storage(c));
    if (!rc && !recovery) rc = normalize(ops->start_init());
    if (rc || recovery) ops->finish(rc);
    return rc;
}
