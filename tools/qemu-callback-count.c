// QEMU 7.x linux-user, one guest thread. Counts the guest instructions from each run of the instruction at begin= to
// the next run of the one at end= (two marker functions' addresses), and prints their average and maximum at exit.
#include <qemu-plugin.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;
static uint64_t count, start, sum, max, blocks;
static uint64_t begin_pc, end_pc;

static void capture(unsigned int cpu, void *user)
{
    (void)cpu;
    if (user == &start) {
        start = count;
    } else {
        const uint64_t cost = count - start;
        sum += cost;
        if (cost > max) max = cost;
        ++blocks;
    }
}

static void translate(qemu_plugin_id_t id, struct qemu_plugin_tb *tb)
{
    (void)id;
    const size_t n = qemu_plugin_tb_n_insns(tb);
    for (size_t i = 0; i < n; ++i) {
        struct qemu_plugin_insn *insn = qemu_plugin_tb_get_insn(tb, i);
        const uint64_t addr = qemu_plugin_insn_vaddr(insn);
        if (addr == begin_pc || addr == end_pc)
            qemu_plugin_register_vcpu_insn_exec_cb(insn, capture, QEMU_PLUGIN_CB_NO_REGS,
                                                  addr == begin_pc ? &start : NULL);
        qemu_plugin_register_vcpu_insn_exec_inline(insn, QEMU_PLUGIN_INLINE_ADD_U64, &count, 1);
    }
}

static void report(qemu_plugin_id_t id, void *user)
{
    (void)id;
    (void)user;
    if (blocks)
        fprintf(stderr, "Guest instructions per process call: average %.1f, max %" PRIu64 " (%" PRIu64 " blocks)\n",
                (double)sum / blocks, max, blocks);
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t *info, int argc, char **argv)
{
    (void)info;
    if (argc != 2 || strncmp(argv[0], "begin=", 6) || strncmp(argv[1], "end=", 4)) return -1;
    begin_pc = strtoull(argv[0] + 6, NULL, 16);
    end_pc = strtoull(argv[1] + 4, NULL, 16);
    if (!begin_pc || !end_pc || begin_pc == end_pc) return -1;
    qemu_plugin_register_vcpu_tb_trans_cb(id, translate);
    qemu_plugin_register_atexit_cb(id, report, NULL);
    return 0;
}
