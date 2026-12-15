/* =====================================================================
 * tools/check_contract.c — 接入契约校验器（成员五提供，供成员一/二/三和 AI 自检）
 *
 * 用途：任何人写完自己的 trace_xxx() 之后，先跑这个再交给成员五。
 *      它不看你代码怎么写，只用"契约"去检查你填出来的 Trace.steps[]：
 *
 *        A. 结构不变量（对任何算法都必须成立，共 12 条，见文件末尾说明）
 *        B. 回归值（只对 FIFO / LRU / Clock 三种已知算法，用题目给定的
 *           短例与三类序列的缺页数做金标准，专抓"LRU 退化成 FIFO"这类
 *           结构上看着合法、语义其实错了的实现）
 *
 * 编译（在工程根目录）：
 *   gcc -std=c11 -Wall -Wextra -I. -o check_contract.exe tools/check_contract.c fifo.c lru.c clock.c
 *
 * 用法：
 *   .\check_contract.exe            校验三种已知算法（结构 + 回归）
 *   .\check_contract.exe LRU        只校验 LRU
 *   .\check_contract.exe -c         校验并把缺页数表打印出来（便于登记回归值）
 *   .\check_contract.exe OPT        校验新算法 OPT：只跑结构不变量，并打印缺页数
 *
 * 退出码：0 = 全部通过；1 = 有违反项（会逐条打印）。
 * ===================================================================== */
#include "paging.h"

#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <stdlib.h>

/* ---------------- 契约里固定的测试序列（与 main.c 一致） ---------------- */

static const int SEQ_S1[] = { 1,2,3,4, 1,2,3,4, 1,2,3,4, 1,2,3,4, 1,2,3,4, 1,2,3,4 };
static const int SEQ_S2[] = { 1,2,1,3,1,2,1,3,2,1, 4,5,4,6,4,5,6,4,5,4 };
static const int SEQ_S3[] = { 1,2,1,9,2,10,1,11,2,1, 9,2,10,1,2,11,1,2 };
static const int SEQ_S4[] = { 7,0,1,2,0,3,0,4,2,3 };
static const int SEQ_S5[] = { 1,2,3,4,1,2,5,1,2,3,4,5 };

#define NELEM(a) ((int)(sizeof(a) / sizeof((a)[0])))

typedef struct { const char *id; const char *name; const int *seq; int n; } SeqDef;

static const SeqDef SEQS[] = {
    { "S1_cycle",  "S1 循环访问",        SEQ_S1, NELEM(SEQ_S1) },
    { "S2_local",  "S2 局部集中访问",    SEQ_S2, NELEM(SEQ_S2) },
    { "S3_scan",   "S3 局部+一次性扫描", SEQ_S3, NELEM(SEQ_S3) },
    { "S4_short",  "S4 手工推演短例",    SEQ_S4, NELEM(SEQ_S4) },
    { "S5_belady", "S5 Belady 异常实例", SEQ_S5, NELEM(SEQ_S5) },
};
#define NSEQ NELEM(SEQS)

/* 只用于结构不变量的边界输入：1 次访问、全命中、全不同页、1 框、8 框 */
static const int EDGE_ONE[]   = { 0 };
static const int EDGE_HIT[]   = { 0,0,0,0,0 };
static const int EDGE_DIST[]  = { 0,1,2,3,4,5,6,7,8,9,10,11 };
static const int EDGE_MIX[]   = { 2,2,1,1,3,3,2,1 };
static const int EDGE_SINGLE[]= { 5,5,6,6,5 };

/* ---------------- B. 回归值：三种已知算法的金标准缺页数 ----------------
 * 行 = 算法，列 = S1/S2/S3/S4/S5，每格是 2/3/4/5 框的缺页次数。
 * 这些数字来自题目给定的短例与三类序列，已在三位成员的原始输出上交叉核验过；
 * 学员的实现在这些输入上必须完全一致，否则说明规则理解有偏差。            */
typedef struct { const char *algo; int f[NSEQ][4]; } Golden;

static const Golden GOLDEN[] = {
    { "FIFO",  { {24,24,4,4}, {15,6,6,6}, {16,12,7,5}, {9,9,6,6},   {12,9,10,5} } },
    { "LRU",   { {24,24,4,4}, {14,6,6,6}, {17,11,8,5}, {9,8,6,6},   {12,10,8,5} } },
    { "Clock", { {24,24,4,4}, {15,6,6,6}, {16,12,9,5}, {9,7,6,6},   {12,9,10,5} } },
};
#define NGOLDEN NELEM(GOLDEN)

/* ---------------- 工具 ---------------- */

static int g_violations = 0;
static const char *g_algo = "";
static int g_nf = 0;
static const char *g_seq = "";

static void fail(int step, const char *what, const char *detail)
{
    g_violations++;
    if (g_violations <= 40)   /* 同一算法自检不必刷屏，够定位就行 */
        printf("    [违反] %s / %s / %d 框 / 第 %d 步：%s%s%s\n",
               g_algo, g_seq, g_nf, step, what,
               detail && *detail ? " —— " : "",
               detail && *detail ? detail : "");
}

static int is_clock(const char *algo) { return strcmp(algo, "Clock") == 0; }
static int is_fifo_lru(const char *algo)
{
    return strcmp(algo, "FIFO") == 0 || strcmp(algo, "LRU") == 0;
}

/* 算法名比较不分大小写：Trace.algo 填 "Demo" 而命令行传 "DEMO" 也算一致
 * （契约要求 Trace.algo 填算法的规范写法，不要求大小写与命令行完全相同） */
static int ci_equal(const char *a, const char *b)
{
    if (!a || !b) return 0;
    while (*a && *b) {
        if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return 0;
        a++; b++;
    }
    return *a == *b;
}

/* ---------------- A. 结构不变量 ---------------- */

static void check_one(const int *refs, int n, int nframes, const char *algo)
{
    Trace t;
    if (trace_run(refs, n, nframes, algo, &t) != 0) {
        fail(0, "trace_run() 返回 -1", "算法名不认识或参数越界");
        return;
    }

    g_algo = algo;
    g_nf = nframes;
    g_seq = "edge";

    /* 11. 头部字段必须如实填写 */
    if (!t.algo || !ci_equal(t.algo, algo)) {
        char b2[120];
        snprintf(b2, sizeof(b2), "Trace.algo 应为 \"%s\"，实际 \"%s\"",
                 algo, t.algo ? t.algo : "(null)");
        fail(0, "Trace.algo 与实际算法不符", b2);
    }
    if (t.nframes != nframes) fail(0, "Trace.nframes 填错", "");
    if (t.n != n)             fail(0, "Trace.n 填错", "");
    if (t.hits + t.faults != n)
        fail(0, "hits + faults != n", "命中与缺页必须覆盖每一次访问");

    int prev_faults = 0;
    int prev[MAX_FRAMES];
    for (int i = 0; i < nframes; i++) prev[i] = NO_PAGE;

    for (int s = 0; s < n; s++) {
        const StepRec *r = &t.steps[s];
        const int page = refs[s];
        char buf[160];

        /* 1. 步号与页号必须与输入一一对应 */
        if (r->step != s + 1) fail(s + 1, "step 不是 1..n 连续", "");
        if (r->page != page)  fail(s + 1, "page 与输入序列不符", "");

        /* 2. 结果只有三种 */
        if (r->result != R_HIT && r->result != R_LOAD && r->result != R_EVICT)
            fail(s + 1, "result 取值非法", "");

        /* 3. "访问前是否命中" 必须与 result 一致 */
        int pre_hit = -1;
        for (int i = 0; i < nframes; i++) if (prev[i] == page) { pre_hit = i; break; }
        if (pre_hit >= 0 && r->result != R_HIT)
            fail(s + 1, "该页访问前就在页框里，却判成缺页", "");
        if (pre_hit < 0 && r->result == R_HIT)
            fail(s + 1, "该页访问前不在页框里，却判成命中", "");

        /* 4. 命中：页框内容必须一页不动 */
        if (r->result == R_HIT) {
            for (int i = 0; i < nframes; i++)
                if (r->slots[i] != prev[i]) {
                    snprintf(buf, sizeof(buf), "第 %d 号框 由 %d 变成 %d", i, prev[i], r->slots[i]);
                    fail(s + 1, "命中时页框内容被改动了", buf);
                    break;
                }
            if (r->evicted != NO_PAGE)
                fail(s + 1, "命中却填了被淘汰页", "");
        }

        /* 5. R_LOAD：访问前必须存在空闲框 */
        if (r->result == R_LOAD) {
            int free_any = 0, first_free = -1;
            for (int i = 0; i < nframes; i++)
                if (prev[i] == NO_PAGE) { free_any = 1; if (first_free < 0) first_free = i; }
            if (!free_any) fail(s + 1, "判为装入空框，但访问前没有空闲框", "");
            if (r->evicted != NO_PAGE) fail(s + 1, "装入空框却填了被淘汰页", "");

            /* 契约放宽：装入时 evicted_slot 允许 NO_PAGE（成员一/二）或装入的框号（成员三），
             * 但若填了框号，必须是【编号最小的空闲框】（FIFO/LRU 的规定）或 Clock 指针位置。
             * 展示层只在 R_EVICT 时读这个字段，所以两种都合法。 */
            if (is_fifo_lru(algo) && first_free >= 0 &&
                r->evicted_slot != NO_PAGE && r->evicted_slot != first_free) {
                snprintf(buf, sizeof(buf), "应装入 %d 号空框，实际填了 %d",
                         first_free, r->evicted_slot);
                fail(s + 1, "空闲框选择与契约不符", buf);
            }
        }

        /* 命中时：不能有淘汰，evicted_slot 必须是 NO_PAGE */
        if (r->result == R_HIT && r->evicted_slot != NO_PAGE)
            fail(s + 1, "命中时 evicted_slot 应为 NO_PAGE", "");

        /* 6. R_EVICT：被淘汰页必须真的在 evicted_slot 里，新页必须落到同一个框 */
        if (r->result == R_EVICT) {
            if (r->evicted_slot < 0 || r->evicted_slot >= nframes) {
                fail(s + 1, "evicted_slot 越界", "");
            } else {
                if (prev[r->evicted_slot] == NO_PAGE)
                    fail(s + 1, "淘汰了一个本来就空的页框", "");
                else if (r->evicted != prev[r->evicted_slot]) {
                    snprintf(buf, sizeof(buf), "填的是 %d，实际该框是 %d",
                             r->evicted, prev[r->evicted_slot]);
                    fail(s + 1, "被淘汰页与页框内容不符", buf);
                }
                if (r->slots[r->evicted_slot] != page)
                    fail(s + 1, "新页没有落在被淘汰页的页框里", "");
                for (int i = 0; i < nframes; i++)
                    if (i != r->evicted_slot && r->slots[i] != prev[i]) {
                        fail(s + 1, "淘汰时改动了其它页框", "");
                        break;
                    }
            }
        }

        /* 7. 访问后页框里不允许出现重复页号 */
        for (int i = 0; i < nframes; i++) {
            if (r->slots[i] == NO_PAGE) continue;
            for (int j = i + 1; j < nframes; j++)
                if (r->slots[j] == r->slots[i]) {
                    snprintf(buf, sizeof(buf), "页 %d 同时占了 %d 与 %d 号框",
                             r->slots[i], i, j);
                    fail(s + 1, "页框内容重复", buf);
                }
        }

        /* 8. 累计缺页必须与逐次判定一致 */
        int expect_faults = prev_faults + (r->result == R_HIT ? 0 : 1);
        if (r->fault_so_far != expect_faults) {
            snprintf(buf, sizeof(buf), "应为 %d，填的是 %d", expect_faults, r->fault_so_far);
            fail(s + 1, "fault_so_far 不连续", buf);
        }

        /* 9. order[] 的合法性（FIFO/LRU 用，Clock 约定为空） */
        if (is_clock(algo)) {
            if (r->order_len != 0)
                fail(s + 1, "Clock 不使用 order[]，应填 order_len = 0", "");
        } else {
            int occupied = 0;
            for (int i = 0; i < nframes; i++) if (r->slots[i] != NO_PAGE) occupied++;
            if (r->order_len != occupied) {
                snprintf(buf, sizeof(buf), "已占用 %d 个框，order_len = %d",
                         occupied, r->order_len);
                fail(s + 1, "order_len 与已占用框数不符", buf);
            }
            for (int i = 0; i < r->order_len; i++) {
                if (r->order[i] < 0 || r->order[i] >= nframes) {
                    fail(s + 1, "order[] 里的页框号越界", "");
                    break;
                }
                if (r->slots[r->order[i]] == NO_PAGE) {
                    fail(s + 1, "order[] 里出现了空页框", "");
                    break;
                }
                for (int j = i + 1; j < r->order_len; j++)
                    if (r->order[j] == r->order[i]) {
                        fail(s + 1, "order[] 里页框号重复", "");
                        break;
                    }
            }
            /* 10. 淘汰的必须是上一步 order[0]（FIFO 队首 / LRU 最久未使用） */
            if (r->result == R_EVICT && s > 0) {
                const StepRec *p = &t.steps[s - 1];
                if (p->order_len > 0 && p->order[0] != r->evicted_slot) {
                    snprintf(buf, sizeof(buf), "上一步 order[0] = %d，实际淘汰 %d 号框",
                             p->order[0], r->evicted_slot);
                    fail(s + 1, "淘汰位置与 order[0] 不符", buf);
                }
            }
        }

        /* 12. Clock 专用字段：不用时必须写哨兵值，用时必须自洽 */
        if (is_clock(algo)) {
            if (r->pointer_before < 0 || r->pointer_before >= nframes)
                fail(s + 1, "pointer_before 越界", "");
            if (r->pointer_after < 0 || r->pointer_after >= nframes)
                fail(s + 1, "pointer_after 越界", "");
            if (s > 0) {
                const StepRec *p = &t.steps[s - 1];
                if (r->pointer_before != p->pointer_after) {
                    snprintf(buf, sizeof(buf), "上一步结束在 %d，本步却从 %d 开始",
                             p->pointer_after, r->pointer_before);
                    fail(s + 1, "指针不连续", buf);
                }
            }
            for (int i = 0; i < nframes; i++)
                if (r->reference_bits[i] != 0 && r->reference_bits[i] != 1)
                    { fail(s + 1, "引用位只能是 0 或 1", ""); break; }
        } else {
            for (int i = 0; i < nframes; i++)
                if (r->reference_bits[i] != NO_PAGE) {
                    fail(s + 1, "非 Clock 算法应把引用位填 NO_PAGE", "");
                    break;
                }
            if (r->pointer_before != NO_PAGE || r->pointer_after != NO_PAGE)
                fail(s + 1, "非 Clock 算法应把指针填 NO_PAGE", "");
        }

        for (int i = 0; i < nframes; i++) prev[i] = r->slots[i];
        prev_faults = r->fault_so_far;
    }
}

/* 边界输入结构校验（1 框、8 框、全命中、全不同页） */
static void check_edges(const char *algo)
{
    struct { const int *seq; int n; } E[] = {
        { EDGE_ONE,    NELEM(EDGE_ONE)    },
        { EDGE_HIT,    NELEM(EDGE_HIT)    },
        { EDGE_DIST,   NELEM(EDGE_DIST)   },
        { EDGE_MIX,    NELEM(EDGE_MIX)    },
        { EDGE_SINGLE, NELEM(EDGE_SINGLE) },
    };
    for (int i = 0; i < NELEM(E); i++)
        for (int nf = 1; nf <= MAX_FRAMES; nf++) {
            if (E[i].n > MAX_REFS) continue;
            check_one(E[i].seq, E[i].n, nf, algo);
        }
}

/* ---------------- B. 回归值比对 ---------------- */

static const Golden *find_golden(const char *algo)
{
    for (int i = 0; i < NGOLDEN; i++)
        if (strcmp(GOLDEN[i].algo, algo) == 0) return &GOLDEN[i];
    return NULL;
}

static void print_fault_table(const char *algo)
{
    printf("    %-6s", algo);
    for (int i = 0; i < NSEQ; i++) {
        printf(" | %s", SEQS[i].id);
        for (int nf = 2; nf <= 5; nf++) {
            Trace t;
            if (trace_run(SEQS[i].seq, SEQS[i].n, nf, algo, &t) != 0) { printf(" ??"); continue; }
            printf(" %d", t.faults);
        }
    }
    printf("\n");
}

static void check_golden(const char *algo)
{
    const Golden *g = find_golden(algo);
    if (!g) {
        printf("  · %s 不在金标准表内（新算法），跳过回归比对；请把下面的缺页数登记进契约文档：\n", algo);
        print_fault_table(algo);
        return;
    }
    int bad = 0;
    for (int i = 0; i < NSEQ; i++)
        for (int k = 0; k < 4; k++) {
            int nf = k + 2;
            Trace t;
            if (trace_run(SEQS[i].seq, SEQS[i].n, nf, algo, &t) != 0) { bad++; continue; }
            if (t.faults != g->f[i][k]) {
                printf("    [回归不符] %s / %s / %d 框：应为 %d 次，实际 %d 次\n",
                       algo, SEQS[i].id, nf, g->f[i][k], t.faults);
                g_algo = algo; g_seq = SEQS[i].id; g_nf = nf;
                g_violations++;
                bad++;
            }
        }
    if (bad == 0)
        printf("  · %s 回归值：20 组（5 序列 × 2~5 框）全部与金标准一致\n", algo);
}

/* ---------------- 主程序 ---------------- */

int main(int argc, char **argv)
{
    const char *only = NULL;
    int show_table = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-c") == 0) show_table = 1;
        else only = argv[i];
    }

    const char *algos[N_ALGO];
    int nalgo = 0;
    if (only) { algos[nalgo++] = only; }
    else for (int i = 0; i < N_ALGO; i++) algos[nalgo++] = ALGO_NAMES[i];

    printf("=== 接入契约自检 ===\n");

    int fatal = 0;
    for (int a = 0; a < nalgo; a++) {
        const char *algo = algos[a];
        Trace probe;
        if (trace_run(SEQ_S4, NELEM(SEQ_S4), 3, algo, &probe) != 0) {
            printf("\n[%s] 无法运行：trace_run() 返回 -1。\n", algo);
            printf("  原因通常是：算法名没在 trace_run() 里分支，或 .c 没加进编译命令。\n");
            fatal = 1;
            continue;
        }
        printf("\n[%s]\n", algo);

        int before = g_violations;

        /* A1. 五条正式序列 × 2~5 框 */
        for (int i = 0; i < NSEQ; i++)
            for (int nf = 2; nf <= 5; nf++) {
                g_algo = algo; g_seq = SEQS[i].id; g_nf = nf;
                check_one(SEQS[i].seq, SEQS[i].n, nf, algo);
            }
        /* A2. 边界输入 × 1~8 框 */
        g_algo = algo; g_seq = "edge"; g_nf = 0;
        check_edges(algo);

        int struct_bad = g_violations - before;
        if (struct_bad == 0)
            printf("  · 结构不变量：12 条 × %d 组输入（含 1~8 框边界）全部通过\n",
                   NSEQ * 4 + 25);

        /* B. 回归值 */
        check_golden(algo);

        if (show_table) print_fault_table(algo);
    }

    printf("\n=== 结论：%s（违反项 %d）===\n",
           g_violations == 0 && !fatal ? "通过，可以交给成员五整合" :
           (fatal ? "有算法无法运行，先修分派/编译" : "未通过，先修上面标出的项"),
           g_violations);
    return (g_violations == 0 && !fatal) ? 0 : 1;
}

/* =====================================================================
 * 附：12 条结构不变量（就是上面检查的东西，写代码时照着对）
 *
 *   1  step 必须是 1..n 连续，page 必须等于输入序列对应位置
 *   2  result 只能是 R_HIT / R_LOAD / R_EVICT
 *   3  访问前该页在框中 ⇔ R_HIT；不在框中 ⇔ R_LOAD 或 R_EVICT
 *   4  命中时各页框内容一页都不能变，且 evicted 必须填 NO_PAGE
 *   5  R_LOAD 时访问前必须有空闲框，evicted 填 NO_PAGE；
 *      FIFO/LRU 必须选【编号最小】的空闲框（Clock 按指针位置，不受此限）；
 *      evicted_slot 允许填 NO_PAGE 或装入的框号（历史实现两种都有，展示层只在
 *      R_EVICT 时读它，故契约刻意放宽）
 *   6  R_EVICT 时 evicted 必须等于该框访问前的内容，新页必须落在同一个框，
 *      其它页框不得变动（页框号不变，只换内容）
 *   7  访问后页框里不允许出现两个相同的页号
 *   8  fault_so_far 必须等于"上一次的值 + 本次是否缺页"
 *   9  非 Clock：order_len 等于已占用框数，order[] 合法、不重复、不含空框；
 *      Clock：order_len 必须为 0
 *  10  非 Clock：淘汰的框必须等于【上一步的 order[0]】（FIFO 队首 / LRU 最久未使用）
 *  11  Trace 头部的 algo / nframes / n 如实填写，且 hits + faults == n
 *  12  Clock：pointer ∈ [0, nframes)，且本步 pointer_before == 上一步 pointer_after；
 *      非 Clock：reference_bits[] 与两个指针字段必须全为 NO_PAGE
 * ===================================================================== */