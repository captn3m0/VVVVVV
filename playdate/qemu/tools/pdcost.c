// QEMU TCG plugin: charges each code address what the Playdate's external RAM would, see cost.py for the report
#include <glib.h>
#include <inttypes.h>
#include <qemu-plugin.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

QEMU_PLUGIN_EXPORT int qemu_plugin_version = QEMU_PLUGIN_VERSION;

enum { C_INSN, C_STACK_BYTES, C_STORE_BYTES, C_DMISS_SEQ, C_DMISS_RAND, C_IMISS_SEQ, C_IMISS_RAND, C_COUNT };
enum { PHASES = 4, LINE = 32, BUCKET_SHIFT = 5, DSETS = 128, DWAYS = 4, ISETS = 256, IWAYS = 2 };

typedef struct { uint64_t lo, hi; } Range;
typedef struct { uint64_t pc; uint32_t bytes; uint32_t insns; } Block;

static Range slow_data[8];
static int slow_data_n;
static Range slow_code;
static Range stack_now;
static uint64_t mark_addr, stack_addr, frames_addr;
static uint64_t code_buckets;
static uint64_t* cost[PHASES];
static uint64_t phase_total[PHASES][C_COUNT];
static uint64_t frame_total[PHASES][C_COUNT];
static unsigned phase;
static uint64_t bucket;
static uint64_t last_line = ~0ull;
static uint64_t last_store_end;
static uint64_t dtag[DSETS][DWAYS], itag[ISETS][IWAYS];
static uint64_t dage[DSETS][DWAYS], iage[ISETS][IWAYS];
static uint64_t tick;
static uint64_t frames;
static uint64_t win_first, win_last = ~0ull;
static Range watch;
static uint64_t cur_pc;
enum { WATCH = 4096 };
static uint64_t watch_key[WATCH], watch_bytes[WATCH];
static const char* out_path = "cost.txt";
static FILE* frame_log;
static double ns_store = 26.0, ns_seq = 860.0, ns_rand = 1500.0, ns_insn = 4.7;

static inline void charge(int what, uint64_t n)
{
    if (frames >= win_first && frames <= win_last)
    {
        cost[phase][bucket * C_COUNT + what] += n;
    }
    phase_total[phase][what] += n;
}

static inline int in_slow_data(uint64_t a)
{
    for (int i = 0; i < slow_data_n; i++)
    {
        if (a >= slow_data[i].lo && a < slow_data[i].hi)
        {
            return 1;
        }
    }
    return 0;
}

// One cache lookup; a miss replaces the least recently used way when fill is set
static inline int touch(uint64_t* tags, uint64_t* ages, int ways, uint64_t line, int fill)
{
    int old = 0;
    for (int w = 0; w < ways; w++)
    {
        if (tags[w] == line)
        {
            ages[w] = ++tick;
            return 1;
        }
        old = ages[w] < ages[old] ? w : old;
    }
    if (fill)
    {
        tags[old] = line;
        ages[old] = ++tick;
    }
    return 0;
}

static inline void bus_read(uint64_t line, int seq_cost, int rand_cost)
{
    charge(line == last_line + 1 ? seq_cost : rand_cost, 1);
    last_line = line;
}

static void frame_flush(void)
{
    if (frame_log)
    {
        fprintf(frame_log, "%" PRIu64, frames);
        for (int p = 0; p < PHASES; p++)
        {
            const uint64_t* now = phase_total[p];
            uint64_t* was = frame_total[p];
            double ns = (double) (now[C_INSN] - was[C_INSN]) * ns_insn
                + (double) (now[C_STACK_BYTES] - was[C_STACK_BYTES] + now[C_STORE_BYTES] - was[C_STORE_BYTES]) * ns_store
                + (double) (now[C_DMISS_SEQ] - was[C_DMISS_SEQ] + now[C_IMISS_SEQ] - was[C_IMISS_SEQ]) * ns_seq
                + (double) (now[C_DMISS_RAND] - was[C_DMISS_RAND] + now[C_IMISS_RAND] - was[C_IMISS_RAND]) * ns_rand;
            fprintf(frame_log, " %.0f", ns / 1000.0);
            memcpy(was, now, sizeof(frame_total[p]));
        }
        fprintf(frame_log, "\n");
    }
}

static void on_mem(unsigned int cpu, qemu_plugin_meminfo_t info, uint64_t vaddr, void* udata)
{
    const unsigned size = 1u << qemu_plugin_mem_size_shift(info);
    if (qemu_plugin_mem_is_store(info))
    {
        if (vaddr == mark_addr || vaddr == stack_addr || vaddr == stack_addr + 4 || vaddr == frames_addr)
        {
            const uint64_t v = qemu_plugin_mem_get_value(info).data.u32;
            if (vaddr == mark_addr)
            {
                phase = v < PHASES ? (unsigned) v : 0;
            }
            else if (vaddr == frames_addr)
            {
                frame_flush();
                frames++;
            }
            else
            {
                *(vaddr == stack_addr ? &stack_now.lo : &stack_now.hi) = v;
            }
        }
        if (!in_slow_data(vaddr))
        {
            return;
        }
        // A write that does not continue the previous one costs about 0.35 us more on the device, 13 bytes' worth
        charge(vaddr >= stack_now.lo && vaddr < stack_now.hi ? C_STACK_BYTES : C_STORE_BYTES, size + (vaddr != last_store_end ? 13 : 0));
        last_store_end = vaddr + size;
        if (cur_pc >= watch.lo && cur_pc < watch.hi && frames >= win_first && frames <= win_last)
        {
            uint64_t key = (vaddr >> 10) + 1, slot = key % WATCH;
            while (watch_key[slot] && watch_key[slot] != key) slot = (slot + 1) % WATCH;
            watch_key[slot] = key;
            watch_bytes[slot] += size;
        }
        last_line = ~0ull;
        return;
    }
    if (!in_slow_data(vaddr))
    {
        return;
    }
    for (uint64_t line = vaddr / LINE; line <= (vaddr + size - 1) / LINE; line++)
    {
        if (!touch(dtag[line % DSETS], dage[line % DSETS], DWAYS, line, 1))
        {
            bus_read(line, C_DMISS_SEQ, C_DMISS_RAND);
        }
    }
}

static void on_block(unsigned int cpu, void* udata)
{
    const Block* b = udata;
    cur_pc = b->pc;
    if (b->pc < slow_code.lo || b->pc >= slow_code.hi)
    {
        bucket = code_buckets;
        return;
    }
    bucket = (b->pc - slow_code.lo) >> BUCKET_SHIFT;
    charge(C_INSN, b->insns);
    for (uint64_t line = b->pc / LINE; line <= (b->pc + b->bytes - 1) / LINE; line++)
    {
        if (!touch(itag[line % ISETS], iage[line % ISETS], IWAYS, line, 1))
        {
            bus_read(line, C_IMISS_SEQ, C_IMISS_RAND);
        }
    }
}

static void on_translate(struct qemu_plugin_tb* tb, void* udata)
{
    const size_t n = qemu_plugin_tb_n_insns(tb);
    Block* b = g_new0(Block, 1);
    b->pc = qemu_plugin_tb_vaddr(tb) & ~1ull;
    b->insns = (uint32_t) n;
    for (size_t i = 0; i < n; i++)
    {
        struct qemu_plugin_insn* insn = qemu_plugin_tb_get_insn(tb, i);
        b->bytes += (uint32_t) qemu_plugin_insn_size(insn);
        qemu_plugin_register_vcpu_mem_cb(insn, on_mem, QEMU_PLUGIN_CB_NO_REGS, QEMU_PLUGIN_MEM_RW, NULL);
    }
    qemu_plugin_register_vcpu_tb_exec_cb(tb, on_block, QEMU_PLUGIN_CB_NO_REGS, b);
}

static void on_finish(void* udata)
{
    FILE* f = fopen(out_path, "w");
    if (!f)
    {
        return;
    }
    frame_flush();
    if (win_first != 0 || win_last != ~0ull)
    {
        frames = (frames < win_last ? frames : win_last) - win_first + 1;
    }
    fprintf(f, "# frames %" PRIu64 " code %" PRIx64 " bucket %d ns %g %g %g %g\n", frames, slow_code.lo, 1 << BUCKET_SHIFT, ns_insn, ns_store,
        ns_seq, ns_rand);
    for (unsigned p = 0; p < PHASES; p++)
    {
        for (uint64_t b = 0; b <= code_buckets; b++)
        {
            const uint64_t* c = &cost[p][b * C_COUNT];
            if (c[0] | c[1] | c[2] | c[3] | c[4] | c[5] | c[6])
            {
                fprintf(f, "%u %" PRIx64, p, b);
                for (int i = 0; i < C_COUNT; i++)
                {
                    fprintf(f, " %" PRIu64, c[i]);
                }
                fprintf(f, "\n");
            }
        }
    }
    for (int i = 0; i < WATCH; i++)
    {
        if (watch_bytes[i] >= 4096)
        {
            fprintf(f, "# watch %" PRIx64 " %" PRIu64 "\n", (watch_key[i] - 1) << 10, watch_bytes[i]);
        }
    }
    fclose(f);
    if (frame_log)
    {
        fclose(frame_log);
    }
}

static Range parse_range(const char* v)
{
    Range r;
    char* end = NULL;
    r.lo = strtoull(v, &end, 16);
    r.hi = end && *end == '-' ? strtoull(end + 1, NULL, 16) : r.lo;
    return r;
}

QEMU_PLUGIN_EXPORT int qemu_plugin_install(qemu_plugin_id_t id, const qemu_info_t* info, int argc, char** argv)
{
    for (int i = 0; i < argc; i++)
    {
        char* eq = strchr(argv[i], '=');
        const char* v = eq ? eq + 1 : "";
        if (g_str_has_prefix(argv[i], "data=") && slow_data_n < 8) slow_data[slow_data_n++] = parse_range(v);
        else if (g_str_has_prefix(argv[i], "code=")) slow_code = parse_range(v);
        else if (g_str_has_prefix(argv[i], "mark=")) mark_addr = strtoull(v, NULL, 16);
        else if (g_str_has_prefix(argv[i], "stack=")) stack_addr = strtoull(v, NULL, 16);
        else if (g_str_has_prefix(argv[i], "frames=")) frames_addr = strtoull(v, NULL, 16);
        else if (g_str_has_prefix(argv[i], "out=")) out_path = g_strdup(v);
        else if (g_str_has_prefix(argv[i], "watch=")) watch = parse_range(v);
        else if (g_str_has_prefix(argv[i], "first=")) win_first = strtoull(v, NULL, 10);
        else if (g_str_has_prefix(argv[i], "last=")) win_last = strtoull(v, NULL, 10);
        else if (g_str_has_prefix(argv[i], "perframe=")) frame_log = fopen(v, "w");
    }
    code_buckets = (slow_code.hi - slow_code.lo + (1 << BUCKET_SHIFT) - 1) >> BUCKET_SHIFT;
    for (int p = 0; p < PHASES; p++)
    {
        cost[p] = g_new0(uint64_t, (code_buckets + 1) * C_COUNT);
    }
    memset(dtag, 0xFF, sizeof(dtag));
    memset(itag, 0xFF, sizeof(itag));
    qemu_plugin_register_vcpu_tb_trans_cb(id, on_translate, NULL);
    qemu_plugin_register_atexit_cb(id, on_finish, NULL);
    return 0;
}
