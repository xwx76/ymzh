/* =====================================================================
 * fifo.c  —  成员一交付物：FIFO 页面置换 + 轨迹输出
 *
 * 本文件不含任何其他算法。成员二的 LRU、成员三的 Clock 由他们各自
 * 新建 lru.c / clock.c 实现，签名与 trace_fifo 完全一致。
 * ===================================================================== */
#include "paging.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

/* 三算法的规范名（成员五新增）：顺序即所有对照表的列顺序 */
const char *const ALGO_NAMES[N_ALGO] = { "FIFO", "LRU", "Clock" };

/* ---------------- 基本工具 ---------------- */

const char *result_cn(Result r)
{
    switch (r) {
    case R_HIT:  return "命中";
    case R_LOAD: return "缺页-装入";
    default:     return "缺页-淘汰";
    }
}

int parse_seq(const char *s, int *out, int cap)
{
    int n = 0;
    const char *p = s ? s : "";
    while (*p) {
        char *end = NULL;
        long v;
        while (*p == ' ' || *p == '\t' || *p == ',') p++;
        if (!*p) break;
        v = strtol(p, &end, 10);
        if (end == p || v < 0 || n >= cap) return -1;
        out[n++] = (int)v;
        p = end;
    }
    return n;
}

/* UTF-8 显示宽度：CJK 字符算 2 列，否则终端表格会错位 */
int utf8_width(const char *s)
{
    int w = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        unsigned int cp;
        if (*p < 0x80) {
            p++;  w += 1;
        } else if ((*p & 0xE0) == 0xC0) {
            p += 2;  w += 1;
        } else if ((*p & 0xF0) == 0xE0) {
            cp = ((unsigned)(p[0] & 0x0F) << 12) |
                 ((unsigned)(p[1] & 0x3F) << 6) |
                  (unsigned)(p[2] & 0x3F);
            p += 3;
            w += (cp >= 0x2E80) ? 2 : 1;
        } else {
            p += 4;  w += 2;
        }
    }
    return w;
}

static void pad_to(FILE *f, const char *s, int width)
{
    int w = utf8_width(s);
    fputs(s, f);
    for (int i = w; i < width; i++) fputc(' ', f);
}

/* 把一句话按 UTF-8 原样写进文件（供 Markdown 用） */
static void put_utf8(FILE *f, const char *s) { fputs(s, f); }

/* =====================================================================
 * FIFO  ——  成员一的核心实现
 *
 * 状态：
 *   slot[]  : 固定页框，下标 = 物理页框号，模拟真实硬件里页框位置不变
 *   q[]     : 队列，只存"已占用的页框号"，按装入先后排列
 *             队首 = 最早装入的页 = 下一个淘汰者
 *
 * 规则（写报告"队列规则"一节时照抄）：
 *   ① 初始：队列空，全部页框空闲。FIFO 没有指针，"队首"就是淘汰位置。
 *   ② 命中：slot 与 q 都不变。FIFO 不记录访问历史——这是它与 LRU 的唯一区别。
 *   ③ 缺页且有空闲框：装进编号最小的空闲框，该框号入队尾，不产生淘汰。
 *   ④ 缺页且无空闲框：队首 q[0] 出队 -> 该页框被新页覆盖（页框号不变）
 *                     -> 该页框重新入队尾。
 * ===================================================================== */
void trace_fifo(const int *refs, int n, int nframes, Trace *t)
{
    int slot[MAX_FRAMES];
    int q[MAX_FRAMES];
    int qlen = 0;
    int faults = 0, hits = 0;

    for (int i = 0; i < nframes; i++) slot[i] = NO_PAGE;

    t->algo    = "FIFO";
    t->nframes = nframes;
    t->n       = n;

    for (int s = 0; s < n; s++) {
        StepRec *r = &t->steps[s];
        const int page = refs[s];
        int where = -1;                 /* 命中时所在页框 */
        int evicted = NO_PAGE;          /* 被淘汰的页号 */
        int vframe  = NO_PAGE;          /* 被覆盖的页框号 */

        r->step = s + 1;
        r->page = page;

        /* --- 查是否命中 --- */
        for (int i = 0; i < nframes; i++)
            if (slot[i] == page) { where = i; break; }

        if (where >= 0) {
            /* 规则②：命中，队列不动 */
            hits++;
            r->result = R_HIT;
        } else {
            faults++;
            int free_frame = -1;
            for (int i = 0; i < nframes; i++)
                if (slot[i] == NO_PAGE) { free_frame = i; break; }

            if (free_frame >= 0) {
                /* 规则③：有空闲框，只装入 */
                slot[free_frame] = page;
                q[qlen++] = free_frame;
                r->result = R_LOAD;
            } else {
                /* 规则④：队首淘汰 */
                vframe  = q[0];
                evicted = slot[vframe];
                for (int i = 1; i < qlen; i++) q[i - 1] = q[i];   /* 队首出队 */
                qlen--;
                slot[vframe] = page;                              /* 覆盖 */
                q[qlen++] = vframe;                               /* 重新入队尾 */
                r->result = R_EVICT;
            }
        }

        /* 记录访问后的快照 */
        r->evicted      = evicted;
        r->evicted_slot = vframe;
        r->fault_so_far = faults;
        r->order_len    = qlen;
        r->pointer_before = NO_PAGE;
        r->pointer_after  = NO_PAGE;
        for (int i = 0; i < nframes; i++) {
            r->slots[i] = slot[i];
            r->order[i] = (i < qlen) ? q[i] : NO_PAGE;
            r->reference_bits[i] = NO_PAGE;
        }
    }

    t->faults = faults;
    t->hits   = hits;
}

/* =====================================================================
 * 统一入口
 * ===================================================================== */
int trace_run(const int *refs, int n, int nframes, const char *algo, Trace *t)
{
    char up[8] = {0};

    if (n <= 0 || n > MAX_REFS || nframes < 1 || nframes > MAX_FRAMES) return -1;
    for (int i = 0; i < 7 && algo[i]; i++)
        up[i] = (char)toupper((unsigned char)algo[i]);

    if (strcmp(up, "FIFO") == 0) {
        trace_fifo(refs, n, nframes, t);
        return 0;
    }
    if (strcmp(up, "LRU") == 0) {
        trace_lru(refs, n, nframes, t);
        return 0;
    }
    if (strcmp(up, "CLOCK") == 0) {
        trace_clock(refs, n, nframes, t);
        return 0;
    }
    return -1;
}

/* =====================================================================
 * 终端表格
 * ===================================================================== */
void print_trace(const Trace *t, FILE *out)
{
    if (strcmp(t->algo, "Clock") == 0) {
        print_clock_trace(t, out);
        return;
    }
    const int nf = t->nframes;
    const int ncol = 4 + nf + 2;               /* 基础4列 + 页框 + 队列 + 累计 */
    /* 最长的一列可能是最多 8 个页号拼成的队列；为避免 snprintf 截断，留足空间。 */
    char cell[MAX_REFS + 1][16][128];
    int  width[16];

    snprintf(cell[0][0], 32, "步");
    snprintf(cell[0][1], 32, "访问页");
    snprintf(cell[0][2], 32, "结果");
    snprintf(cell[0][3], 32, "淘汰页");
    for (int i = 0; i < nf; i++) snprintf(cell[0][4 + i], 32, "页框%d", i);
    snprintf(cell[0][4 + nf], 32, "队列(旧→新)");
    snprintf(cell[0][ncol - 1], 32, "累计缺页");

    for (int s = 0; s < t->n; s++) {
        const StepRec *r = &t->steps[s];
        char *row = cell[s + 1][0];
        int c = 4;

        snprintf(cell[s + 1][0], 32, "%d", r->step);
        snprintf(cell[s + 1][1], 32, "%d", r->page);
        snprintf(cell[s + 1][2], 32, "%s", result_cn(r->result));
        if (r->evicted == NO_PAGE) snprintf(cell[s + 1][3], 32, "—");
        else snprintf(cell[s + 1][3], 32, "%d", r->evicted);

        for (int i = 0; i < nf; i++, c++) {
            if (r->slots[i] == NO_PAGE) snprintf(cell[s + 1][c], 32, "—");
            else snprintf(cell[s + 1][c], 32, "%d", r->slots[i]);
        }

        {
            char qs[128] = "";
            for (int i = 0; i < r->order_len; i++) {
                char one[16];
                snprintf(one, sizeof(one), "%s%d", i ? "," : "", r->slots[r->order[i]]);
                strncat(qs, one, sizeof(qs) - strlen(qs) - 1);
            }
            snprintf(cell[s + 1][c++], sizeof(cell[0][0]), "%s", qs[0] ? qs : "—");
        }
        snprintf(cell[s + 1][ncol - 1], 32, "%d", r->fault_so_far);
        (void)row;
    }

    for (int j = 0; j < ncol; j++) {
        width[j] = 0;
        for (int i = 0; i <= t->n; i++) {
            int w = utf8_width(cell[i][j]);
            if (w > width[j]) width[j] = w;
        }
    }

    for (int i = 0; i <= t->n; i++) {
        if (i == 1) {
            for (int j = 0; j < ncol; j++) {
                for (int k = 0; k < width[j]; k++) fputc('-', out);
                fputs(j == ncol - 1 ? "\n" : "-+-", out);
            }
        }
        for (int j = 0; j < ncol; j++) {
            pad_to(out, cell[i][j], width[j]);
            if (j != ncol - 1) fputs(" | ", out);
        }
        fputc('\n', out);
    }
}

/* =====================================================================
 * Markdown / CSV 导出
 * ===================================================================== */
void write_trace_md(FILE *f, const Trace *t, const char *title)
{
    if (strcmp(t->algo, "Clock") == 0) {
        write_clock_trace_md(f, t, title);
        return;
    }
    const int nf = t->nframes;

    if (title) fprintf(f, "**%s**\n\n", title);

    put_utf8(f, "| # | 访问页 | 结果 | 被淘汰页 |");
    for (int i = 0; i < nf; i++) fprintf(f, " 页框%d |", i);
    put_utf8(f, " 队列(旧→新) | 累计缺页 |\n");

    put_utf8(f, "|:--:|:--:|:--:|:--:|");
    for (int i = 0; i < nf + 2; i++) put_utf8(f, ":--:|");
    put_utf8(f, "\n");

    for (int s = 0; s < t->n; s++) {
        const StepRec *r = &t->steps[s];
        fprintf(f, "| %d | %d | %s | ", r->step, r->page, result_cn(r->result));
        if (r->evicted == NO_PAGE) put_utf8(f, "—");
        else fprintf(f, "%d", r->evicted);
        put_utf8(f, " | ");

        for (int i = 0; i < nf; i++) {
            if (r->slots[i] == NO_PAGE) put_utf8(f, "—");
            else fprintf(f, "%d", r->slots[i]);
            put_utf8(f, " | ");
        }

        if (r->order_len == 0) put_utf8(f, "—");
        for (int i = 0; i < r->order_len; i++)
            fprintf(f, "%s%d", i ? "," : "", r->slots[r->order[i]]);
        fprintf(f, " | %d |\n", r->fault_so_far);
    }

    fprintf(f, "\n> %s：序列长度 %d，页框数 %d，缺页 **%d** 次，命中 %d 次，缺页率 **%.1f%%**。\n\n",
            t->algo, t->n, t->nframes, t->faults, t->hits,
            t->n ? 100.0 * t->faults / t->n : 0.0);
}

void write_trace_csv(FILE *f, const Trace *t, const char *seq_name)
{
    if (strcmp(t->algo, "Clock") == 0) {
        write_clock_trace_csv(f, t, seq_name);
        return;
    }
    fprintf(f, "seq,algo,nframes,step,page,result,evicted,evicted_slot");
    for (int i = 0; i < t->nframes; i++) fprintf(f, ",frame%d", i);
    fputs(",order,faults_so_far\n", f);

    for (int s = 0; s < t->n; s++) {
        const StepRec *r = &t->steps[s];
        fprintf(f, "%s,%s,%d,%d,%d,%d,%d,%d",
                seq_name, t->algo, t->nframes, r->step, r->page,
                (int)r->result, r->evicted, r->evicted_slot);
        for (int i = 0; i < t->nframes; i++) fprintf(f, ",%d", r->slots[i]);
        fputc(',', f);
        /* order 里含逗号，必须加引号，否则用 Excel/pandas 读会让列错位 */
        fputc('"', f);
        for (int i = 0; i < r->order_len; i++)
            fprintf(f, "%s%d", i ? "," : "", r->slots[r->order[i]]);
        fputc('"', f);
        fprintf(f, ",%d\n", r->fault_so_far);
    }
}
