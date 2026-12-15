/* =====================================================================
 * paging.h  —  页面置换模拟 · 全组共用数据结构（成员五维护）
 *
 * 题目二：FIFO / LRU / Clock 三算法统一轨迹结构。
 * 本文件是**唯一的**结构定义，成员一/二/三改动算法时不要复制、不要修改本文件的结构。
 *
 *   - 成员一 提供 trace_fifo()、parse_seq()、轨迹表格/导出
 *   - 成员二 提供 trace_lru()
 *   - 成员三 提供 trace_clock()、Clock 专用字段与导出
 *   - 成员五 负责本文件、main.c、README 与整合
 *
 * 三个 .c 文件的函数签名完全一致，成员五的驱动与演示程序只消费
 * Trace.steps[] 这一个数据源，不重复实现算法。
 *
 * ★ 动手前先读根目录《接口契约.md》（12 条不变量 + 自检方法）；
 *   写完后跑 tools/check_contract.c 生成的自检程序，退出码 0 才可交付。
 * ===================================================================== */
#ifndef PAGING_H
#define PAGING_H

#include <stdio.h>

/* 契约版本：结构或字段语义变化时由成员五递增，并在《接口契约.md》登记 */
#define CONTRACT_VERSION 1

#define MAX_FRAMES 8     /* 题目要求 2~5，留余量便于做"页框数扫描" */
#define MAX_REFS   64    /* 题目要求单条序列 <= 30 */
#define NO_PAGE   (-1)   /* 空页框 / 无淘汰 的哨兵值 */

/* 单次访问的结果：命中 / 缺页且装入空闲框 / 缺页且淘汰旧页 */
typedef enum { R_HIT = 0, R_LOAD = 1, R_EVICT = 2 } Result;

/* 一次访问之后的完整状态快照，一行表格就是一帧。
 * 字段级契约（必填 / 条件填 / 不适用时填什么）见《接口契约.md》第 4 节。 */
typedef struct {
    int     step;                  /* 第几次访问，从 1 开始，连续 */
    int     page;                  /* 本次访问的页号（== refs[step-1]） */
    Result  result;
    int     evicted;               /* 被淘汰页号；命中与装入时为 NO_PAGE */
    int     evicted_slot;          /* 被覆盖的页框号；命中时为 NO_PAGE */
    int     slots[MAX_FRAMES];     /* 访问后各页框内容，NO_PAGE 表示空 */
    int     order[MAX_FRAMES];     /* 淘汰顺序（最该淘汰 -> 最不该），存页框号 */
    int     order_len;             /* 已占用框数；Clock 必须填 0 */
    /* Clock 专用快照。FIFO/LRU 不使用时均写 NO_PAGE，便于前端统一读取。 */
    int     reference_bits[MAX_FRAMES];
    int     pointer_before;        /* 本次访问开始时的 Clock 指针 */
    int     pointer_after;         /* 本次访问完成后的 Clock 指针 */
    int     fault_so_far;          /* 累计缺页次数 */
} StepRec;

typedef struct {
    const char *algo;              /* 算法规范名，如 "FIFO" / "LRU" / "Clock" */
    int      nframes;
    int      n;
    int      faults;
    int      hits;
    StepRec  steps[MAX_REFS];
} Trace;

/* ---- 成员一交付物 ---- */
void trace_fifo(const int *refs, int n, int nframes, Trace *t);
/* ---- 成员二交付物 ---- */
void trace_lru(const int *refs, int n, int nframes, Trace *t);
/* ---- 成员三交付物 ---- */
void trace_clock(const int *refs, int n, int nframes, Trace *t);

/* 统一入口：大小写不敏感地接受 "FIFO" / "LRU" / "CLOCK"。
 * 成功返回 0，参数越界或算法名不认识返回 -1。 */
int  trace_run(const int *refs, int n, int nframes, const char *algo, Trace *t);

/* 三算法的规范名，供对照表与分派循环使用（成员五新增） */
#define N_ALGO 3
extern const char *const ALGO_NAMES[N_ALGO];   /* {"FIFO","LRU","Clock"} */

/* ---- 工具与输出 ---- */
int  parse_seq(const char *s, int *out, int cap);   /* "7,0,1" -> 个数；出错 -1 */
const char *result_cn(Result r);
int  utf8_width(const char *s);                     /* 中文按 2 列宽，保证表格对齐 */
void print_trace(const Trace *t, FILE *out);        /* 终端自测 */
void write_trace_md(FILE *f, const Trace *t, const char *title);  /* 报告用 */
void write_trace_csv(FILE *f, const Trace *t, const char *seq_name);

/* Clock 使用引用位和指针的专用展示；通用输出函数会自动分派到它们。 */
void print_clock_trace(const Trace *t, FILE *out);
void write_clock_trace_md(FILE *f, const Trace *t, const char *title);
void write_clock_trace_csv(FILE *f, const Trace *t, const char *seq_name);

#endif /* PAGING_H */

/* =====================================================================
 * 【接入点】新算法接进来只需三步（不需要改动本文件的结构定义）
 *
 *   1. 新建 youralgo.c，实现
 *        void trace_xxx(const int *refs, int n, int nframes, Trace *t);
 *      起手模板见 skeleton/algo_template.c。
 *
 *   2. 在上面"交付物"区域加一行声明：
 *        void trace_xxx(const int *refs, int n, int nframes, Trace *t);
 *
 *   3. 在 fifo.c 的 trace_run() 里加一段分派：
 *        if (strcmp(up, "XXX") == 0) { trace_xxx(refs, n, nframes, t); return 0; }
 *
 *   4. 自检（必须退出码 0）：
 *        gcc -std=c11 -Wall -Wextra -I. -o check_contract.exe ^
 *            tools/check_contract.c fifo.c lru.c clock.c youralgo.c
 *        .\check_contract.exe XXX
 *
 *   5. 想让它进对照表：把算法名加进 fifo.c 的 ALGO_NAMES 并同步 N_ALGO，
 *      由成员五确认后再改（其它文件成员五维护）。
 * ===================================================================== */
