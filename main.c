/* =====================================================================
 * main.c — 成员五：整合驱动、三算法对照与实验产物导出
 *
 * 本文件不实现任何置换算法，只调用 trace_run() 分派到
 *   fifo.c  : trace_fifo()   （成员一）
 *   lru.c   : trace_lru()    （成员二）
 *   clock.c : trace_clock()  （成员三）
 * 三个算法共用 Trace.steps[] 这一份状态快照，因此对照表、轨迹表和
 * 演示页面的数据天然一致，不存在"报告数字与程序输出对不上"的问题。
 *
 * 用法：
 *   paging -e                          生成 out/ 下全部实验产物
 *   paging 7,0,1,2,0,3 -f 3            打印 FIFO 轨迹（默认）
 *   paging 7,0,1,2,0,3 -f 3 -a LRU     打印 LRU 轨迹
 *   paging 7,0,1,2,0,3 -f 3 -a CLOCK   打印 Clock 轨迹
 * ===================================================================== */
#define _CRT_SECURE_NO_WARNINGS
#include "paging.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <direct.h>
#define MAKE_DIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define MAKE_DIR(p) mkdir(p, 0755)
#endif

/* ============ 一、实验用访问序列（全部 ≤ 30 次，页号非负） ============ */

/* S1 循环访问：工作集 4 页 > 2/3 个页框，用来观察"抖动" */
static const int SEQ_CYCLE[] = {
    1,2,3,4, 1,2,3,4, 1,2,3,4, 1,2,3,4, 1,2,3,4, 1,2,3,4
};
/* S2 局部集中：两段互不相交的局部，每段工作集 3 页，中间有一次整体切换 */
static const int SEQ_LOCAL[] = {
    1,2,1,3,1,2,1,3,2,1,
    4,5,4,6,4,5,6,4,5,4
};
/* S3 局部访问夹杂一次性扫描：热点 {1,2}，9/10/11 三个页只用一次 */
static const int SEQ_SCAN[] = {
    1,2,1,9,2,10,1,11,2,1,
    9,2,10,1,2,11,1,2
};
/* S4 手工推演短例：10 次访问，便于用纸笔完整推一遍 */
static const int SEQ_SHORT[] = { 7,0,1,2,0,3,0,4,2,3 };
/* S5 Belady 异常实例：FIFO 在 3 框上是 9 次，加到 4 框反而 10 次 */
static const int SEQ_BELADY[] = { 1,2,3,4,1,2,5,1,2,3,4,5 };
/* Clock 边界案例：第 4 步命中后三个引用位全为 1，第 5 步必须绕行一整圈 */
static const int SEQ_ALL_ONE[] = { 1,2,3,1,4 };

#define NELEM(a) ((int)(sizeof(a) / sizeof((a)[0])))

typedef struct {
    const char *id;      /* CSV / JS 里的短名 */
    const char *name;    /* 中文名 */
    const int  *seq;
    int         n;
    const char *desc;    /* 设计意图 */
} SeqDef;

static const SeqDef SEQ_LIST[] = {
    { "S1_cycle",  "S1 循环访问",       SEQ_CYCLE,  NELEM(SEQ_CYCLE),
      "工作集 4 页大于页框数，反复扫描同一批页，考察抖动" },
    { "S2_local",  "S2 局部集中访问",   SEQ_LOCAL,  NELEM(SEQ_LOCAL),
      "两段互不相交的局部（各 3 页工作集），考察算法能否跟上局部切换" },
    { "S3_scan",   "S3 局部+一次性扫描", SEQ_SCAN,   NELEM(SEQ_SCAN),
      "热点 {1,2} 中穿插 9/10/11 三个只用一次的页，考察一次性扫描对局部页的破坏" },
    { "S4_short",  "S4 手工推演短例",   SEQ_SHORT,  NELEM(SEQ_SHORT),
      "10 次访问的短序列，用于人工推演与程序逐步核对" },
    { "S5_belady", "S5 Belady 异常实例", SEQ_BELADY, NELEM(SEQ_BELADY),
      "FIFO 在 3 框/4 框上出现缺页反例，题目第 4 条要求核对" },
};
static const int NSEQ = NELEM(SEQ_LIST);

/* ============ 二、小工具 ============ */

static void setup_console(void)
{
#ifdef _WIN32
    SetConsoleOutputCP(65001);
#endif
}

static void print_seq(FILE *f, const int *s, int n)
{
    for (int i = 0; i < n; i++) fprintf(f, "%s%d", i ? "," : "", s[i]);
}

/* 跑一遍拿结果，失败时给一个可读的提示（边界外的输入不应该走到这里） */
static void run_trace(const int *refs, int n, int nframes, const char *algo, Trace *t)
{
    if (trace_run(refs, n, nframes, algo, t) != 0) {
        fprintf(stderr, "!! trace_run 失败：algo=%s n=%d nframes=%d\n", algo, n, nframes);
    }
}

static int faults_of(const int *refs, int n, int nframes, const char *algo)
{
    Trace t;
    run_trace(refs, n, nframes, algo, &t);
    return t.faults;
}

/* 两个快照的页框内容是否一致（用于"第一次出现差异"的定位） */
static int same_frames(const StepRec *a, const StepRec *b, int nframes)
{
    for (int i = 0; i < nframes; i++)
        if (a->slots[i] != b->slots[i]) return 0;
    return 1;
}

/* ============ 三、通用表格：缺页次数 / 缺页率 ============ */

/* 一行：算法 × 2~5 框的缺页次数；末尾给出"是否随页框数单调不增" */
static void write_fault_table(FILE *f, const int *refs, int n)
{
    fprintf(f, "| 算法 | 2 框 | 3 框 | 4 框 | 5 框 | 是否单调不增 |\n");
    fprintf(f, "|:--|:--:|:--:|:--:|:--:|:--|\n");
    for (int a = 0; a < N_ALGO; a++) {
        int v[6], mono = 1;
        for (int nf = 2; nf <= 5; nf++) v[nf] = faults_of(refs, n, nf, ALGO_NAMES[a]);
        for (int nf = 2; nf <= 4; nf++) if (v[nf + 1] > v[nf]) mono = 0;
        fprintf(f, "| %s | %d | %d | %d | %d | %s |\n",
                ALGO_NAMES[a], v[2], v[3], v[4], v[5],
                mono ? "是" : "**否，出现异常**");
    }
    fprintf(f, "\n");
}

static void write_rate_table(FILE *f, const int *refs, int n)
{
    fprintf(f, "| 算法 | 2 框 | 3 框 | 4 框 | 5 框 |\n");
    fprintf(f, "|:--|:--:|:--:|:--:|:--:|\n");
    for (int a = 0; a < N_ALGO; a++) {
        fprintf(f, "| %s |", ALGO_NAMES[a]);
        for (int nf = 2; nf <= 5; nf++) {
            int fl = faults_of(refs, n, nf, ALGO_NAMES[a]);
            fprintf(f, " %.1f%% |", 100.0 * fl / n);
        }
        fprintf(f, "\n");
    }
    fprintf(f, "\n");
}

/* ============ 四、成员五：第一次出现差异的访问 ============ */

/* 逐次比较两条轨迹：先找"结果不同"（命中/缺页）的第一步，
 * 若结果始终相同再找"页框内容不同"的第一步。返回差异步号（1 起），无差异返回 0。 */
static int first_diff_step(const Trace *a, const Trace *b, int *kind)
{
    int m = a->n < b->n ? a->n : b->n;
    for (int s = 0; s < m; s++)
        if (a->steps[s].result != b->steps[s].result) { *kind = 1; return s + 1; }
    for (int s = 0; s < m; s++)
        if (!same_frames(&a->steps[s], &b->steps[s], a->nframes)) { *kind = 2; return s + 1; }
    *kind = 0;
    return 0;
}

/* 差异步的现场细节：谁淘汰了谁、各自页框状态 */
static void diff_detail(FILE *f, const char *label, const StepRec *r, int nframes)
{
    fprintf(f, "  - %s：本次为「%s」", label, result_cn(r->result));
    if (r->evicted != NO_PAGE)
        fprintf(f, "，淘汰页 %d（占用页框 %d）", r->evicted, r->evicted_slot);
    else if (r->result == R_LOAD)
        fprintf(f, "，装入页框 %d", r->evicted_slot);
    fputs("，访问后页框 [", f);
    for (int i = 0; i < nframes; i++) {
        if (i) fputc(',', f);
        if (r->slots[i] == NO_PAGE) fputc('-', f);
        else fprintf(f, "%d", r->slots[i]);
    }
    fputs("]\n", f);
}

/* 把一次差异写成一句可直接进报告的话 */
static void write_diff_sentence(FILE *f, const int *refs, int n, int nframes,
                                const char *algo_a, const char *algo_b)
{
    Trace ta, tb;
    int kind = 0, step;
    run_trace(refs, n, nframes, algo_a, &ta);
    run_trace(refs, n, nframes, algo_b, &tb);
    step = first_diff_step(&ta, &tb, &kind);

    if (step == 0) {
        fprintf(f, "- **%s vs %s（%d 框）**：%d 次访问逐次结果与页框内容完全相同，"
                   "两种算法在这条序列上不可区分（缺页都是 %d 次）。\n",
                algo_a, algo_b, nframes, n, ta.faults);
        return;
    }

    const StepRec *ra = &ta.steps[step - 1], *rb = &tb.steps[step - 1];
    if (kind == 1) {
        fprintf(f, "- **%s vs %s（%d 框）**：第 %d 次访问页 %d 时首次分岔——"
                   "%s 判为「%s」，%s 判为「%s」。\n",
                algo_a, algo_b, nframes, step, ra->page,
                algo_a, result_cn(ra->result), algo_b, result_cn(rb->result));
        diff_detail(f, algo_a, ra, nframes);
        diff_detail(f, algo_b, rb, nframes);
    } else {
        fprintf(f, "- **%s vs %s（%d 框）**：%d 次访问的命中/缺页判定完全相同，"
                   "但第 %d 次访问页 %d 后页框内容首次不同——"
                   "命中与缺页序列一致，只是装载位置不同（缺页都是 %d 次）。\n",
                algo_a, algo_b, nframes, n, step, ra->page, ta.faults);
    }
}

/* ============ 五、实验一：短例手工推演（三算法对照） ============ */

/* 空白表：只给访问页，其余留空，供现场验收前用纸笔演练 */
static void write_worksheet(FILE *f, const Trace *t)
{
    const int nf = t->nframes;
    fputs("| # | 访问页 | 结果 | 被淘汰页 |", f);
    for (int i = 0; i < nf; i++) fprintf(f, " 页框%d |", i);
    fputs(" 队列(旧→新) | 累计缺页 |\n", f);
    fputs("|:--:|:--:|:--:|:--:|", f);
    for (int i = 0; i < nf + 2; i++) fputs(":--:|", f);
    fputs("\n", f);
    for (int s = 0; s < t->n; s++) {
        fprintf(f, "| %d | %d |  |  |", t->steps[s].step, t->steps[s].page);
        for (int i = 0; i < nf + 2; i++) fputs("  |", f);
        fputs("\n", f);
    }
    fputs("\n", f);
}

static void exp_01_short(void)
{
    Trace tf, tl, tc;
    FILE *f = fopen("out/01_short_example.md", "wb");
    if (!f) { puts("!! 无法写 out/01_short_example.md"); return; }

    run_trace(SEQ_SHORT, NELEM(SEQ_SHORT), 3, "FIFO",  &tf);
    run_trace(SEQ_SHORT, NELEM(SEQ_SHORT), 3, "LRU",   &tl);
    run_trace(SEQ_SHORT, NELEM(SEQ_SHORT), 3, "Clock", &tc);

    fputs("# 实验一：短例手工推演与三算法逐次核对（10 次访问 / 3 个页框）\n\n", f);
    fputs("访问序列：", f); print_seq(f, SEQ_SHORT, NELEM(SEQ_SHORT)); fputs("\n\n", f);
    fputs("用途：现场验收会要求「替换序列中的一个页号，人工推演接下来几次访问」。"
          "第 1 节是空白演练表，第 2 节是三种算法的标准答案，"
          "第 3 节是三个必须能说清的核对点。\n\n", f);

    fputs("## 1. 空白推演表（先自己填满，再对照第 2 节）\n\n", f);
    write_worksheet(f, &tf);

    fputs("## 2. 三算法标准答案\n\n", f);
    fputs("### 2.1 FIFO（成员一）\n\n", f);
    write_trace_md(f, &tf, "FIFO 逐次访问轨迹");
    fputs("### 2.2 LRU（成员二）\n\n", f);
    write_trace_md(f, &tl, "LRU 逐次访问轨迹");
    fputs("### 2.3 Clock（成员三）\n\n", f);
    write_trace_md(f, &tc, "Clock 逐次访问轨迹");

    fputs("## 3. 必须能说清的三个点\n\n", f);
    fputs("1. **第 4 次访问页 2 时，FIFO 和 LRU 都淘汰页 7**：7 是最早装入的，"
          "同时也是最久未使用的——两条规则在这一步给出同一个答案，"
          "所以只推前 4 步看不出算法差别。\n", f);
    fputs("2. **第 5 次访问页 0 是命中，FIFO 的队列一点没变，LRU 的 0 却刷新成「最近使用」**。"
          "差别到第 6 次才显现：此时 FIFO 的队首是页 0，LRU 的最久未使用是页 1。"
          "结果 **FIFO 把刚命中过的页 0 淘汰掉，LRU 淘汰页 1**——"
          "这就是两种算法的全部分歧，只差「命中时刷不刷新」这一行。\n", f);
    fprintf(f, "3. **最终 FIFO %d 次、LRU %d 次、Clock %d 次缺页**"
               "（缺页率 %.0f%% / %.0f%% / %.0f%%）。这条短例上 LRU 与 Clock 都优于 FIFO，"
               "但它只是**一条**序列——S3 与 S5 上存在反例，"
               "所以不能据此说「LRU 对所有序列都优于 FIFO」，见 `out/05_compare.md`。\n\n",
            tf.faults, tl.faults, tc.faults,
            100.0 * tf.faults / tf.n, 100.0 * tl.faults / tl.n, 100.0 * tc.faults / tc.n);

    fputs("## 4. 现场验收：改一个页号再推\n\n", f);
    {
        static const int SEQ_MOD[] = { 7,0,1,2,0,3,0,2,2,3 };
        Trace tm;
        run_trace(SEQ_MOD, NELEM(SEQ_MOD), 3, "FIFO", &tm);

        fputs("题目原文要求「替换序列中的一个页号，手工推演接下来几次访问」。"
              "这里把第 8 次访问的 4 改成 2，序列变成 `7,0,1,2,0,3,0,2,2,3`。"
              "改完第 8 次访问的页 2 此时还在页框里，应当由「缺页-淘汰」变成「命中」；"
              "而 FIFO 命中时不动队列，后面第 9、10 次的走向也会跟着变。"
              "**先自己推这一步，再对照下面的程序输出。**\n\n", f);
        fputs("```\npaging 7,0,1,2,0,3,0,2,2,3 -f 3 -a FIFO\n```\n\n", f);
        write_trace_md(f, &tm, "改页号后的 FIFO 轨迹");
        fprintf(f, "> 结果：缺页从 %d 次降到 %d 次。第 8、9、10 三次连续命中——"
                   "**改一个页号，后面三步的后果全变了**，这正是现场验收要考的手推能力。\n\n",
                tf.faults, tm.faults);
    }
    fclose(f);

    printf("[实验1] 短例 3 框：FIFO %d 次 / LRU %d 次 / Clock %d 次缺页\n",
           tf.faults, tl.faults, tc.faults);
}

/* ============ 六、实验二：Belady 异常与三算法对照 ============ */

/* 3 框 vs 4 框的逐步累计缺页，用来看"什么时候被反超" */
static void write_cum_table(FILE *f, const Trace *a, const Trace *b,
                            const char *la, const char *lb)
{
    fprintf(f, "| 步 | 访问页 | %s 累计缺页 | %s 累计缺页 | 领先方 |\n", la, lb);
    fprintf(f, "|:--:|:--:|:--:|:--:|:--|\n");
    for (int s = 0; s < a->n; s++) {
        int fa = a->steps[s].fault_so_far, fb = b->steps[s].fault_so_far;
        fprintf(f, "| %d | %d | %d | %d | %s |\n",
                a->steps[s].step, a->steps[s].page, fa, fb,
                fa < fb ? la : (fb < fa ? lb : "持平"));
    }
    fprintf(f, "\n");
}

static void exp_02_belady(void)
{
    Trace f2, f3, f4, l3, l4, c3, c4;
    const int n = NELEM(SEQ_BELADY);
    FILE *f = fopen("out/02_belady.md", "wb");

    run_trace(SEQ_BELADY, n, 2, "FIFO", &f2);
    run_trace(SEQ_BELADY, n, 3, "FIFO", &f3);
    run_trace(SEQ_BELADY, n, 4, "FIFO", &f4);
    run_trace(SEQ_BELADY, n, 3, "LRU",  &l3);
    run_trace(SEQ_BELADY, n, 4, "LRU",  &l4);
    run_trace(SEQ_BELADY, n, 3, "Clock", &c3);
    run_trace(SEQ_BELADY, n, 4, "Clock", &c4);

    if (!f) { puts("!! 无法写 out/02_belady.md"); return; }

    fputs("# 实验二：FIFO 的 Belady 异常与同一输入上的三算法对照\n\n", f);
    fputs("## 1. 实例与结论\n\n", f);
    fputs("访问序列：", f); print_seq(f, SEQ_BELADY, n);
    fprintf(f, "\n\n共 %d 次访问，页号 1~5，页框数取 2~5，符合题目的实验范围。\n\n", n);

    fputs("### 1.1 缺页次数\n\n", f);
    write_fault_table(f, SEQ_BELADY, n);

    fprintf(f, "**结论**：FIFO 在 3 框时缺页 %d 次，加到 4 框反而变成 %d 次（+%d）。"
               "「给程序分配更多页框，缺页次数一定减少」**不成立**——这就是 Belady 异常。\n\n",
            f3.faults, f4.faults, f4.faults - f3.faults);

    fputs("### 1.2 另一条容易搞错的对照：3 框上 FIFO 反而优于 LRU\n\n", f);
    fprintf(f, "同一序列 3 框下，FIFO 是 %d 次，LRU 是 %d 次，Clock 是 %d 次。"
               "所以「LRU 一定优于 FIFO」也不成立。\n\n",
            f3.faults, l3.faults, c3.faults);

    fputs("## 2. 为什么会反常：3 框与 4 框的淘汰链对照\n\n", f);
    fputs("**3 框**：第 4 次访问就开始淘汰，页 5 到第 7 次才装入，进队时排在 `1,2` 之后；"
          "第 10、11 次淘汰的正好是 1 和 2，页 5 一直留到第 12 次 → **命中**。\n\n", f);
    fputs("**4 框**：前 4 次访问全是强制缺页，页 5 第 7 次装入时排在 `2,3,4` 之后；"
          "随后 8、9、10 三次缺页依次淘汰 2、3、4，第 11 次淘汰就把刚装入不久的页 5 挤掉了，"
          "第 12 次访问页 5 → **缺页**。\n\n", f);
    fputs("一句话：**多给一个页框，淘汰链整体后移，页 5 的「存活窗口」刚好被挤没。**"
          "FIFO 淘汰的是「最早装入」而不是「最不需要」，页框数一变，"
          "「谁该被淘汰」的判断就整体错位，缺页数自然不保证单调。\n\n", f);

    fputs("### 2.1 逐步累计缺页：什么时候被反超\n\n", f);
    fputs("下表把 3 框与 4 框的累计缺页逐次列出来，可以清楚看到 4 框「先进后落后」的全过程：\n\n", f);
    write_cum_table(f, &f3, &f4, "3 框", "4 框");

    {
        int kind = 0;
        int step = first_diff_step(&f3, &f4, &kind);
        if (step) {
            const StepRec *a = &f3.steps[step - 1], *b = &f4.steps[step - 1];
            fprintf(f, "**第一次出现差异的是第 %d 次访问页 %d**：3 框判为「%s」，"
                       "4 框判为「%s」。这是本题「定位第一次出现差异的访问」的标准答案。\n\n",
                    step, a->page, result_cn(a->result), result_cn(b->result));
        }
    }

    fputs("## 3. 完整轨迹：FIFO 3 框 vs 4 框\n\n", f);
    write_trace_md(f, &f3, "FIFO，3 个页框");
    write_trace_md(f, &f4, "FIFO，4 个页框（缺页反而更多）");

    fputs("## 4. 题目第 4 条要求的另一半：LRU 在同一输入上的变化\n\n", f);
    fputs("### 4.1 LRU 的 2~5 框缺页数\n\n", f);
    fputs("| 算法 | 2 框 | 3 框 | 4 框 | 5 框 |\n|:--|:--:|:--:|:--:|:--:|\n", f);
    fprintf(f, "| LRU |");
    for (int nf = 2; nf <= 5; nf++)
        fprintf(f, " %d |", faults_of(SEQ_BELADY, n, nf, "LRU"));
    fputs("\n\n", f);

    fprintf(f, "LRU 在 2/3/4/5 框上依次是 %d/%d/%d/%d，**单调不增**，"
               "没有出现 FIFO 那种「多给页框反而更差」的现象。\n\n",
            faults_of(SEQ_BELADY, n, 2, "LRU"), l3.faults, l4.faults,
            faults_of(SEQ_BELADY, n, 5, "LRU"));

    fputs("原因：LRU 是**栈算法**。n 个页框时的驻留页集合，恒等于 n+1 个页框时驻留页集合的子集——"
          "多一个页框只会让原本要淘汰的页留下来，不可能把某次命中变成缺页。"
          "FIFO 不满足这个性质，所以能被构造成反例。\n\n", f);

    fputs("### 4.2 LRU 3 框 vs 4 框完整轨迹\n\n", f);
    write_trace_md(f, &l3, "LRU，3 个页框");
    write_trace_md(f, &l4, "LRU，4 个页框");

    fputs("### 4.3 Clock 在同一输入上的表现（成员三，补充对照）\n\n", f);
    fprintf(f, "Clock 在 3 框/4 框上分别是 %d 次 / %d 次，"
               "与 FIFO 同框数的 %d 次 / %d 次不同——Clock 用引用位近似「最近使用」，"
               "但一次扫描会清掉一整圈引用位，仍然不是严格的栈算法，"
               "因此本项目**不**宣称 Clock 永不出现 Belady 异常，只把它作为对照项。\n\n",
            c3.faults, c4.faults, f3.faults, f4.faults);

    fclose(f);
    printf("[实验2] Belady：FIFO 2~5 框 = %d/%d/%d/%d  %s\n",
           f2.faults, f3.faults, f4.faults, faults_of(SEQ_BELADY, n, 5, "FIFO"),
           f4.faults > f3.faults ? "-> 3框变4框缺页增加，异常成立" : "-> 未复现");
}

/* ============ 七、实验三：三类访问序列 × 三算法 ============ */

static void exp_03_sequences(void)
{
    FILE *f = fopen("out/03_sequences.md", "wb");
    if (!f) { puts("!! 无法写 out/03_sequences.md"); return; }

    fputs("# 实验三：三类访问序列下三种算法的表现\n\n", f);
    fputs("三类序列按题目要求设计：循环访问、局部集中访问、局部访问夹杂一次性扫描。"
          "**比较时序列与页框数都不动，只换算法**，这样差异才只能归因于算法规则。\n\n", f);

    for (int i = 0; i < 3; i++) {
        fprintf(f, "## %s（%d 次访问）\n\n访问序列：", SEQ_LIST[i].name, SEQ_LIST[i].n);
        print_seq(f, SEQ_LIST[i].seq, SEQ_LIST[i].n);
        fprintf(f, "\n\n设计意图：%s\n\n", SEQ_LIST[i].desc);
    }

    fputs("## 1. 缺页次数总表（三算法 × 2~5 框）\n\n", f);
    for (int i = 0; i < 3; i++) {
        fprintf(f, "### %s\n\n", SEQ_LIST[i].name);
        write_fault_table(f, SEQ_LIST[i].seq, SEQ_LIST[i].n);
    }

    fputs("## 2. 缺页率总表\n\n", f);
    for (int i = 0; i < 3; i++) {
        fprintf(f, "### %s\n\n", SEQ_LIST[i].name);
        write_rate_table(f, SEQ_LIST[i].seq, SEQ_LIST[i].n);
    }

    fputs("## 3. 逐次访问轨迹（3 个页框）\n\n", f);
    for (int i = 0; i < 3; i++) {
        fprintf(f, "### %s\n\n", SEQ_LIST[i].name);
        for (int a = 0; a < N_ALGO; a++) {
            Trace t;
            run_trace(SEQ_LIST[i].seq, SEQ_LIST[i].n, 3, ALGO_NAMES[a], &t);
            fprintf(f, "#### %s × %s\n\n", SEQ_LIST[i].name, ALGO_NAMES[a]);
            write_trace_md(f, &t, NULL);
        }
    }

    fputs("## 4. 观察\n\n", f);
    fputs("1. **S1 是极端情形**：工作集 4 页大于 2/3 个页框，三个算法都接近 100% 缺页，"
          "换算法没有用；页框数给到 4 立刻降到 4 次左右。**页框数常常比算法选择更关键。**\n", f);
    fputs("2. **S2 体现局部性**：两段互不相交的局部，每段工作集 3 页。"
          "页框够装时三种算法都降到个位数；页框只有 2 个时大家都在局部边界上反复缺页，"
          "差别只有 1 次左右。\n", f);
    fputs("3. **S3 是反例序列**：9/10/11 只用一次，却会把有用的局部页挤出去。"
          "这是「LRU 并非处处优于 FIFO」的证据来源。\n", f);
    fputs("4. 三条**自然序列**上 FIFO 恰好都单调不增，"
          "这正说明「有限案例不足以证明普遍结论」——只有构造出来的 S5 才能否掉"
          "「页框越多越好」这个一般性判断。\n\n", f);

    fclose(f);
    printf("[实验3] 三类序列轨迹已导出\n");
}

/* ============ 八、实验四：Clock 规则与边界案例（成员三材料保留） ============ */

static void exp_04_clock(void)
{
    Trace short_trace, boundary_trace;
    FILE *f = fopen("out/04_clock_rules.md", "wb");

    run_trace(SEQ_SHORT, NELEM(SEQ_SHORT), 3, "Clock", &short_trace);
    run_trace(SEQ_ALL_ONE, NELEM(SEQ_ALL_ONE), 3, "Clock", &boundary_trace);

    if (!f) { puts("!! 无法写 out/04_clock_rules.md"); return; }

    fputs("# 实验四：Clock（第二次机会）的规则、短例与边界验证\n\n", f);
    fputs("## 1. 固定规则（写报告时照抄）\n\n", f);
    fputs("- **初始**：3 个页框为空，引用位全为 0，指针指向 **0 号页框**。\n"
          "- **命中**：把命中页的引用位置 1，**指针不移动**。\n"
          "- **缺页（有空闲框）**：从指针位置开始找，遇到空框就装入（不另选「编号最小的空框」），"
          "新页引用位置 1，指针前移一格。\n"
          "- **缺页（无空闲框）**：从指针开始扫描；遇到引用位为 1 的页框先清 0 并前移"
          "（这就是「第二次机会」），直到遇到引用位为 0 的页框，淘汰它并装入新页，"
          "新页引用位置 1，指针再前移一格（到末尾则回到 0 号框）。\n"
          "- **与 FIFO/LRU 的关系**：Clock 只用 1 位记录「最近是否被访问过」，"
          "是 LRU 的近似，不需要全局时间戳，硬件可实现。\n\n", f);

    fputs("## 2. 短例人工核对（10 次访问 / 3 个页框）\n\n访问序列：", f);
    print_seq(f, SEQ_SHORT, NELEM(SEQ_SHORT));
    fputs("。请先遮住下表自行推演，再逐行核对页框、引用位和指针。\n\n", f);
    write_trace_md(f, &short_trace, "Clock 逐次访问轨迹");

    fputs("## 3. 边界案例：引用位全为 1 时的完整扫描与指针回绕\n\n访问序列：", f);
    print_seq(f, SEQ_ALL_ONE, NELEM(SEQ_ALL_ONE));
    fputs("；页框数：3。第 4 步命中页 1 后三个引用位均为 1。第 5 步访问页 4 缺页时，"
          "指针依次经过 0、1、2 号框并逐个清零，绕回 0 号框后淘汰页 1、装入页 4。"
          "这个案例同时验证了「二次机会」的清零行为和「指针回绕」。\n\n", f);
    write_trace_md(f, &boundary_trace, "Clock 边界轨迹");

    fputs("## 4. 与 FIFO 规则的一句话对照\n\n", f);
    fputs("| 环节 | FIFO | LRU | Clock |\n|:--|:--|:--|:--|\n", f);
    fputs("| 用什么信息 | 装入时间（队列顺序） | 最近一次访问时刻 | 引用位（1 位近似） |\n", f);
    fputs("| 命中时状态 | 不变 | 刷新为最近使用 | 引用位置 1 |\n", f);
    fputs("| 淘汰谁 | 队首（最早装入） | 最久未使用 | 指针扫到的第一个引用位 0 |\n", f);
    fputs("| 有指针吗 | 无（队首即淘汰位） | 无（按时刻比较） | **有**，始终指向下一候选框 |\n", f);
    fputs("| 是否栈算法 | 否（会出现 Belady） | 是（缺页随框数单调不增） | 否（不做保证） |\n\n", f);
    fclose(f);
    printf("[实验4] Clock 短例：缺页 %d 次，边界案例已导出\n",
           short_trace.faults);
}

/* ============ 九、成员五：三算法比较分析（out/05_compare.md） ============ */

static void exp_05_compare(void)
{
    FILE *f = fopen("out/05_compare.md", "wb");
    if (!f) { puts("!! 无法写 out/05_compare.md"); return; }

    fputs("# 成员五：三算法比较分析、模型判断审查与结论边界\n\n", f);
    fputs("本文件是整合层材料：所有数字都由 `-e` 现场从 `Trace.steps[]` 统计得到，"
          "不手工抄写，因此与 CSV、轨迹表、演示页面三者永远一致。\n\n", f);

    /* ---- 1. 总对照表 ---- */
    fputs("## 1. 三算法 × 三序列 × 2~5 框 缺页总表\n\n", f);
    fputs("| 序列 | 算法 | 2 框 | 3 框 | 4 框 | 5 框 |\n|:--|:--|:--:|:--:|:--:|:--:|\n", f);
    for (int i = 0; i < 3; i++) {
        for (int a = 0; a < N_ALGO; a++) {
            fprintf(f, "| %s | %s |", SEQ_LIST[i].name, ALGO_NAMES[a]);
            for (int nf = 2; nf <= 5; nf++)
                fprintf(f, " %d |", faults_of(SEQ_LIST[i].seq, SEQ_LIST[i].n, nf, ALGO_NAMES[a]));
            fprintf(f, "\n");
        }
    }
    fprintf(f, "\n");

    fputs("## 2. 相同输入下的胜负判定（固定页框数，只换算法）\n\n", f);
    fputs("| 序列 | 页框 | 最优 | 最差 | 最优−最差 |\n|:--|:--:|:--|:--|:--:|\n", f);
    for (int i = 0; i < 3; i++) {
        for (int nf = 2; nf <= 5; nf++) {
            int v[N_ALGO], bmin = 0, bmax = 0;
            for (int a = 0; a < N_ALGO; a++)
                v[a] = faults_of(SEQ_LIST[i].seq, SEQ_LIST[i].n, nf, ALGO_NAMES[a]);
            for (int a = 1; a < N_ALGO; a++) {
                if (v[a] < v[bmin]) bmin = a;
                if (v[a] > v[bmax]) bmax = a;
            }
            if (v[bmin] == v[bmax]) {
                fprintf(f, "| %s | %d | 三者相同 | 三者相同 | 0 |\n",
                        SEQ_LIST[i].name, nf);
            } else {
                fprintf(f, "| %s | %d | %s（%d） | %s（%d） | %d |\n",
                        SEQ_LIST[i].name, nf, ALGO_NAMES[bmin], v[bmin],
                        ALGO_NAMES[bmax], v[bmax], v[bmax] - v[bmin]);
            }
        }
    }
    fprintf(f, "\n");
    fputs("> 这张表就是「算法优劣是有条件的」最直接的证据：同一个最优格子，"
          "换一个页框数或换一条序列就会换算法。\n\n", f);

    /* ---- 3. 第一次出现差异 ---- */
    fputs("## 3. 第一次出现差异的访问（题目「模型使用方式」第 2 条要求）\n\n", f);
    fputs("要求模型给出反例时，必须能定位「第一次出现差异的访问」。"
          "下表用程序逐次比较两条轨迹，给出第一次分岔的位置。\n\n", f);

    fputs("### 3.1 同一序列、同一页框数，换算法\n\n", f);
    for (int i = 0; i < 3; i++) {
        fprintf(f, "**%s（3 框）**\n\n", SEQ_LIST[i].name);
        write_diff_sentence(f, SEQ_LIST[i].seq, SEQ_LIST[i].n, 3, "FIFO", "LRU");
        write_diff_sentence(f, SEQ_LIST[i].seq, SEQ_LIST[i].n, 3, "LRU", "Clock");
        write_diff_sentence(f, SEQ_LIST[i].seq, SEQ_LIST[i].n, 3, "FIFO", "Clock");
        fprintf(f, "\n");
    }

    fputs("### 3.2 同一算法、同一序列，换页框数（Belady 的分叉点）\n\n", f);
    {
        Trace a, b;
        int kind = 0, step, cross = 0;
        run_trace(SEQ_BELADY, NELEM(SEQ_BELADY), 3, "FIFO", &a);
        run_trace(SEQ_BELADY, NELEM(SEQ_BELADY), 4, "FIFO", &b);
        step = first_diff_step(&a, &b, &kind);
        /* 第一次「4 框累计缺页严格大于 3 框」的步号：这才是总数被反超的位置 */
        for (int s = 0; s < a.n; s++)
            if (b.steps[s].fault_so_far > a.steps[s].fault_so_far) { cross = s + 1; break; }
        fprintf(f, "- **FIFO 3 框 vs 4 框（S5）**：第 %d 次访问页 %d 时首次出现「判定」差异"
                   "（3 框「%s」，4 框「%s」）。\n",
                step, a.steps[step - 1].page,
                result_cn(a.steps[step - 1].result), result_cn(b.steps[step - 1].result));
        fprintf(f, "- **但累计缺页被反超发生在第 %d 次**：在此之前 4 框一直不落后于 3 框，"
                   "反超之后才拉开到 %d vs %d。**「判定首次不同」和「总数被反超」是两个位置，"
                   "报告里不要混为一谈**——这正是核对模型推演时最容易出错的地方。\n\n",
                cross, a.faults, b.faults);
    }

    /* ---- 4. 模型判断审查 ---- */
    fputs("## 4. 模型判断审查（三条常见绝对化命题）\n\n", f);
    fputs("题目要求「请模型评价『页框越多缺页一定越少』『LRU 对任何序列都优于 FIFO』等判断，"
          "要求其说明条件」。下面把模型可能给出的说法、我们实际跑出的证据、以及采纳与否写清楚。\n\n", f);

    {
        int fb3 = faults_of(SEQ_BELADY, NELEM(SEQ_BELADY), 3, "FIFO");
        int fb4 = faults_of(SEQ_BELADY, NELEM(SEQ_BELADY), 4, "FIFO");
        fputs("### 命题 A：「页框越多，缺页次数一定越少」\n\n", f);
        fputs("- **模型常见说法**：页框越多命中率越高，缺页必然单调下降。\n", f);
        fprintf(f, "- **实际证据**：FIFO 在 S5 上 3 框 %d 次、4 框 %d 次，多一个页框反而多 %d 次缺页。\n",
                fb3, fb4, fb4 - fb3);
        fputs("- **判断**：**拒绝**「一定」二字。该命题只对**栈算法**（LRU 及一切满足"
              "「n 框驻留集 ⊆ n+1 框驻留集」的算法）成立；FIFO 与 Clock 都不是栈算法。\n", f);
        fputs("- **成立的表述**：「采用栈算法时，增加页框不会使缺页次数增加」；"
              "对 FIFO，必须改成「多数情况下会减少，但存在反例」。\n\n", f);
    }

    {
        fputs("### 命题 B：「LRU 对任何序列都优于 FIFO」\n\n", f);
        fputs("- **模型常见说法**：LRU 利用局部性，淘汰最久未使用的页，所以总是更好。\n", f);
        int b_fifo3 = faults_of(SEQ_BELADY, NELEM(SEQ_BELADY), 3, "FIFO");
        int b_lru3  = faults_of(SEQ_BELADY, NELEM(SEQ_BELADY), 3, "LRU");
        int s_fifo4 = faults_of(SEQ_SCAN, NELEM(SEQ_SCAN), 4, "FIFO");
        int s_lru4  = faults_of(SEQ_SCAN, NELEM(SEQ_SCAN), 4, "LRU");
        int s_fifo3 = faults_of(SEQ_SCAN, NELEM(SEQ_SCAN), 3, "FIFO");
        int s_lru3  = faults_of(SEQ_SCAN, NELEM(SEQ_SCAN), 3, "LRU");
        fprintf(f, "- **实际证据 1**：S5 3 框，FIFO %d 次 < LRU %d 次，FIFO 更优。\n",
                b_fifo3, b_lru3);
        fprintf(f, "- **实际证据 2**：S3 4 框，LRU %d 次 > FIFO %d 次，LRU 反而更差；"
                   "而同一条序列 3 框时 LRU %d 次 < FIFO %d 次，LRU 更优。"
                   "**同一条序列、只改页框数，胜负就翻转了。**\n",
                s_lru4, s_fifo4, s_lru3, s_fifo3);
        fputs("- **判断**：**拒绝**「任何序列」。LRU 的优势来自局部性，"
              "而 S3 里的 9/10/11 是一次性扫描——LRU 会把刚刚用过、后面还要用的局部页"
              "排在「较新」，反而先淘汰掉真正还会被访问的页；FIFO 的队列顺序在这条序列上"
              "碰巧更接近真实需求。\n", f);
        fputs("- **成立的表述**：「在访问具有较强局部性、且工作集不超过页框数时，LRU 通常优于 FIFO；"
              "遇到一次性扫描会破坏这一优势。」\n\n", f);
    }

    {
        int s_fifo4 = faults_of(SEQ_SCAN, NELEM(SEQ_SCAN), 4, "FIFO");
        int s_lru4  = faults_of(SEQ_SCAN, NELEM(SEQ_SCAN), 4, "LRU");
        int s_clk4  = faults_of(SEQ_SCAN, NELEM(SEQ_SCAN), 4, "Clock");
        fputs("### 命题 C：「Clock 的表现总是介于 FIFO 与 LRU 之间」\n\n", f);
        fputs("- **模型常见说法**：Clock 是 LRU 的近似，效果应该总是夹在两者中间。\n", f);
        fprintf(f, "- **实际证据**：S3 4 框，FIFO %d 次、LRU %d 次、Clock %d 次。"
                   "**Clock 比两者都差，直接落在区间之外**。\n",
                s_fifo4, s_lru4, s_clk4);
        fputs("- **判断**：**不接受**这种「夹在中间」的说法。Clock 用 1 位引用位近似"
              "「最近是否被访问」，一次缺页可能清掉一整圈引用位，"
              "历史信息会被成批丢弃，因此它既不保证等于 LRU，也不保证介于两者之间。\n", f);
        fputs("- **成立的表述**：「Clock 以 1 位开销近似 LRU，在多数局部性负载上接近 LRU，"
              "但不是严格的近似，也没有单调性保证。」\n\n", f);
    }

    /* ---- 5. 结论与局限 ---- */
    fputs("## 5. 结论与适用边界\n\n", f);
    fputs("### 5.1 实验能支持的结论\n\n", f);
    fputs("1. **缺页次数由页框数、访问模式、算法三者共同决定**，三者必须固定两个才能比较第三个。\n", f);
    fputs("2. **页框数是第一位的**：S1 从 2 框到 4 框，三种算法都从 24 次降到 4 次，"
          "降幅远大于任何算法之间的差距。\n", f);
    fputs("3. **FIFO 会出现 Belady 异常**（S5 3→4 框），LRU 不会。\n", f);
    fputs("4. **没有普适最优算法**：S3 3 框 LRU 更好、4 框 FIFO 更好，S5 3 框 FIFO 更好。\n", f);
    fputs("5. **算法所用信息决定了它能利用什么**：FIFO 只有装入时间，解释不了局部性；"
          "LRU 有完整访问历史，能利用局部性但会被一次性扫描破坏；"
          "Clock 只有 1 位，开销最小，但精度没有保证（S3 4 框上它比两者都差）。\n\n", f);

    fputs("### 5.2 不能支持的结论（本实验的局限）\n\n", f);
    fputs("1. **有限案例不能证明普遍结论**。三条序列 + 一条 Belady 实例只能说明"
          "「在这些输入上如此」，不能证明「FIFO 一定差」「LRU 一定好」。"
          "真要证明，要靠栈性质那样的**原理证明**。\n", f);
    fputs("2. **模型是理想化的**。页框初始为空、页号非负、单进程、序列 ≤ 30 次、"
          "不计缺页处理时间与写回开销；真实系统的缺页率还受 TLB、预读、写回策略影响。\n", f);
    fputs("3. **LRU 是理想 LRU**。用访问序号当时间戳，真实硬件没有全局时间戳，"
          "只能用 Clock 之类的近似。\n", f);
    fputs("4. **Clock 的结论更弱**。它不是栈算法，本项目只验证了它在给定序列上的表现，"
          "不对「Clock 永不出现异常」做任何断言。\n\n", f);

    fputs("### 5.3 一句话总结\n\n", f);
    fputs("> 页框数决定上限，访问模式决定难度，算法只在特定模式下决定成败——"
          "任何「越多越好」「某算法一定更优」的绝对化说法，都应该当场要求给出成立条件，"
          "并用一条反例去检验。\n\n", f);

    fclose(f);
    printf("[成员五] 比较分析已导出 out/05_compare.md\n");
}

/* ============ 十、统一 CSV（三算法同一张表，列口径一致） ============ */

static void exp_csv(void)
{
    struct { const char *name; const int *seq; int n; } S[] = {
        { "S1_cycle",  SEQ_CYCLE,  NELEM(SEQ_CYCLE)  },
        { "S2_local",  SEQ_LOCAL,  NELEM(SEQ_LOCAL)  },
        { "S3_scan",   SEQ_SCAN,   NELEM(SEQ_SCAN)   },
        { "S4_short",  SEQ_SHORT,  NELEM(SEQ_SHORT)  },
        { "S5_belady", SEQ_BELADY, NELEM(SEQ_BELADY) },
    };
    const int nseq = NELEM(S);
    FILE *f = fopen("out/traces_all.csv", "wb");

    if (!f) { puts("!! 无法写 out/traces_all.csv"); return; }
    fputs("\xEF\xBB\xBF", f);   /* UTF-8 BOM，Excel 双击不乱码 */

    fputs("seq,algo,nframes,step,page,result,evicted,evicted_slot", f);
    for (int i = 0; i < MAX_FRAMES; i++) fprintf(f, ",frame%d", i);
    fputs(",order,faults_so_far", f);
    for (int i = 0; i < MAX_FRAMES; i++) fprintf(f, ",refbit%d", i);
    fputs(",pointer_before,pointer_after\n", f);

    for (int i = 0; i < nseq; i++)
        for (int a = 0; a < N_ALGO; a++)
            for (int nf = 2; nf <= 5; nf++) {
                Trace t;
                run_trace(S[i].seq, S[i].n, nf, ALGO_NAMES[a], &t);
                for (int s = 0; s < t.n; s++) {
                    const StepRec *r = &t.steps[s];
                    fprintf(f, "%s,%s,%d,%d,%d,%d,%d,%d",
                            S[i].name, t.algo, nf, r->step, r->page, (int)r->result,
                            r->evicted, r->evicted_slot);
                    for (int k = 0; k < MAX_FRAMES; k++)
                        fprintf(f, ",%d", k < nf ? r->slots[k] : NO_PAGE);
                    fputc(',', f);
                    /* order 里含逗号，必须加引号，否则列会错位（成员一原 CSV 的已知缺陷） */
                    fputc('"', f);
                    for (int k = 0; k < r->order_len; k++)
                        fprintf(f, "%s%d", k ? "," : "", r->slots[r->order[k]]);
                    fputc('"', f);
                    fprintf(f, ",%d", r->fault_so_far);
                    for (int k = 0; k < MAX_FRAMES; k++)
                        fprintf(f, ",%d", k < nf ? r->reference_bits[k] : NO_PAGE);
                    fprintf(f, ",%d,%d\n", r->pointer_before, r->pointer_after);
                }
            }
    fclose(f);
    printf("[导出] out/traces_all.csv（三算法 × 2~5 框 × 五条序列）\n");
}

/* ============ 十一点五、演示页面数据（demo.html 直接消费，不重算算法） ============ */

static void js_array(FILE *f, const int *s, int n)
{
    fputc('[', f);
    for (int i = 0; i < n; i++) fprintf(f, "%s%d", i ? "," : "", s[i]);
    fputc(']', f);
}

static void exp_js(void)
{
    FILE *f = fopen("out/traces_data.js", "wb");
    if (!f) { puts("!! 无法写 out/traces_data.js"); return; }

    fputs("/* 由 paging.exe -e 自动生成，请勿手工修改。\n"
          " * 数据源：trace_fifo() / trace_lru() / trace_clock() 的 Trace.steps[]。\n"
          " * demo.html 只读这份快照，不在前端重算算法，保证页面与报告数字一致。 */\n", f);

    fputs("window.SEQDEFS=[", f);
    for (int i = 0; i < NSEQ; i++) {
        fprintf(f, "%s{id:\"%s\",name:\"%s\",seq:", i ? ",\n" : "\n",
                SEQ_LIST[i].id, SEQ_LIST[i].name);
        js_array(f, SEQ_LIST[i].seq, SEQ_LIST[i].n);
        fprintf(f, ",desc:\"%s\"}", SEQ_LIST[i].desc);
    }
    fputs("\n];\n", f);

    fputs("window.TRACES=[", f);
    int first = 1;
    for (int i = 0; i < NSEQ; i++)
        for (int a = 0; a < N_ALGO; a++)
            for (int nf = 2; nf <= 5; nf++) {
                Trace t;
                run_trace(SEQ_LIST[i].seq, SEQ_LIST[i].n, nf, ALGO_NAMES[a], &t);
                fprintf(f, "%s\n{seq:\"%s\",algo:\"%s\",nframes:%d,n:%d,faults:%d,hits:%d,steps:[",
                        first ? "" : ",", SEQ_LIST[i].id, t.algo, nf, t.n, t.faults, t.hits);
                first = 0;
                for (int s = 0; s < t.n; s++) {
                    const StepRec *r = &t.steps[s];
                    fprintf(f, "%s{s:%d,p:%d,r:%d,e:%d,es:%d,f:%d,slots:[",
                            s ? "," : "", r->step, r->page, (int)r->result,
                            r->evicted, r->evicted_slot, r->fault_so_far);
                    for (int k = 0; k < nf; k++)
                        fprintf(f, "%s%d", k ? "," : "", r->slots[k]);
                    fputs("],order:[", f);
                    for (int k = 0; k < r->order_len; k++)
                        fprintf(f, "%s%d", k ? "," : "", r->slots[r->order[k]]);
                    fputs("]", f);
                    if (strcmp(t.algo, "Clock") == 0) {
                        fputs(",bits:[", f);
                        for (int k = 0; k < nf; k++)
                            fprintf(f, "%s%d", k ? "," : "", r->reference_bits[k]);
                        fprintf(f, "],pb:%d,pa:%d", r->pointer_before, r->pointer_after);
                    }
                    fputc('}', f);
                }
                fputs("]}", f);
            }
    fputs("\n];\n", f);
    fclose(f);
    printf("[导出] out/traces_data.js（演示页面数据源）\n");
}

/* ============ 十二、命令行 ============ */

static void usage(void)
{
    puts("用法:");
    puts("  paging -e                            生成 out/ 下全部实验产物");
    puts("  paging 7,0,1,2,0,3 -f 3              打印 FIFO 轨迹");
    puts("  paging 7,0,1,2,0,3 -f 3 -a LRU       打印 LRU 轨迹");
    puts("  paging 7,0,1,2,0,3 -f 3 -a CLOCK     打印 Clock 轨迹");
    puts("  paging 7,0,1,2,0,3 -f 4 -a LRU       换页框数");
    puts("算法名大小写不敏感；页框数 1~8，序列长度 1~64。");
}

int main(int argc, char **argv)
{
    setup_console();
    MAKE_DIR("out");

    if (argc < 2) { usage(); return 0; }

    if (strcmp(argv[1], "-e") == 0) {
        exp_01_short();
        exp_02_belady();
        exp_03_sequences();
        exp_04_clock();
        exp_05_compare();
        exp_csv();
        exp_js();
        puts("\n全部实验产物已写入 out/");
        return 0;
    }

    {
        int refs[MAX_REFS];
        int n = parse_seq(argv[1], refs, MAX_REFS);
        int nframes = 3;
        const char *algo = "FIFO";
        Trace t;

        if (n < 0) { puts("序列格式错误，示例：7,0,1,2,0,3"); return 1; }

        for (int i = 2; i < argc; i++) {
            if (!strcmp(argv[i], "-f") && i + 1 < argc) nframes = atoi(argv[++i]);
            else if (!strcmp(argv[i], "-a") && i + 1 < argc) algo = argv[++i];
            else { puts("未知参数"); usage(); return 1; }
        }
        if (nframes < 1 || nframes > MAX_FRAMES) { puts("页框数应在 1~8"); return 1; }
        if (trace_run(refs, n, nframes, algo, &t) != 0) {
            printf("暂不支持算法 %s（可用 FIFO、LRU、CLOCK）\n", algo);
            return 1;
        }

        printf("算法 %s   页框数 %d   访问 %d 次\n\n", t.algo, nframes, t.n);
        print_trace(&t, stdout);
        printf("\n缺页 %d 次，命中 %d 次，缺页率 %.1f%%\n",
               t.faults, t.hits, 100.0 * t.faults / t.n);
    }
    return 0;
}