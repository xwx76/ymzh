/* =====================================================================
 * clock.c — 成员三交付物：Clock（第二次机会）页面置换
 *
 * 约定：指针初始指向 0 号页框；命中将该页引用位置 1，指针不动。
 * 缺页时从指针开始：空框直接装入；引用位为 1 则清 0 并前移；
 * 遇到引用位为 0 的满页框则淘汰。每次装入/替换后指针前移一格。
 * ===================================================================== */
#include "paging.h"

#include <string.h>

static void put_frames(FILE *out, const StepRec *r, int nframes)
{
    for (int i = 0; i < nframes; i++) {
        if (i) fputc(',', out);
        if (r->slots[i] == NO_PAGE) fputs("-", out);
        else fprintf(out, "%d", r->slots[i]);
    }
}

static void put_bits(FILE *out, const StepRec *r, int nframes)
{
    for (int i = 0; i < nframes; i++) {
        if (i) fputc(',', out);
        fprintf(out, "%d", r->reference_bits[i]);
    }
}

void trace_clock(const int *refs, int n, int nframes, Trace *t)
{
    int slots[MAX_FRAMES];
    int bits[MAX_FRAMES];
    int hand = 0;
    int faults = 0, hits = 0;

    for (int i = 0; i < nframes; i++) {
        slots[i] = NO_PAGE;
        bits[i] = 0;
    }
    t->algo = "Clock";
    t->nframes = nframes;
    t->n = n;

    for (int s = 0; s < n; s++) {
        StepRec *r = &t->steps[s];
        const int page = refs[s];
        int hit_at = NO_PAGE;
        int evicted = NO_PAGE;
        int victim = NO_PAGE;

        r->step = s + 1;
        r->page = page;
        r->pointer_before = hand;

        for (int i = 0; i < nframes; i++)
            if (slots[i] == page) { hit_at = i; break; }

        if (hit_at != NO_PAGE) {
            /* 命中：给该页第二次机会，指针保持不动。 */
            bits[hit_at] = 1;
            hits++;
            r->result = R_HIT;
        } else {
            faults++;
            /* 指针指向空框即可装入；满框且引用位 1 时先清零并继续扫描。 */
            while (slots[hand] != NO_PAGE && bits[hand] == 1) {
                bits[hand] = 0;
                hand = (hand + 1) % nframes;
            }
            victim = hand;
            if (slots[victim] == NO_PAGE) {
                r->result = R_LOAD;
            } else {
                evicted = slots[victim];
                r->result = R_EVICT;
            }
            slots[victim] = page;
            bits[victim] = 1;
            hand = (hand + 1) % nframes;
        }

        r->evicted = evicted;
        r->evicted_slot = victim;
        r->order_len = 0;  /* Clock 不使用 FIFO/LRU 的队列语义。 */
        r->fault_so_far = faults;
        r->pointer_after = hand;
        for (int i = 0; i < nframes; i++) {
            r->slots[i] = slots[i];
            r->reference_bits[i] = bits[i];
            r->order[i] = NO_PAGE;
        }
    }
    t->faults = faults;
    t->hits = hits;
}

void print_clock_trace(const Trace *t, FILE *out)
{
    fprintf(out, "步 | 访问页 | 结果 | 淘汰页 | 页框(0..%d) | 引用位(0..%d) | 指针(前->后) | 累计缺页\n",
            t->nframes - 1, t->nframes - 1);
    for (int s = 0; s < t->n; s++) {
        const StepRec *r = &t->steps[s];
        fprintf(out, "%d | %d | %s | ", r->step, r->page, result_cn(r->result));
        if (r->evicted == NO_PAGE) fputs("-", out); else fprintf(out, "%d", r->evicted);
        fputs(" | ", out); put_frames(out, r, t->nframes);
        fputs(" | ", out); put_bits(out, r, t->nframes);
        fprintf(out, " | %d->%d | %d\n", r->pointer_before, r->pointer_after, r->fault_so_far);
    }
}

void write_clock_trace_md(FILE *f, const Trace *t, const char *title)
{
    if (title) fprintf(f, "**%s**\n\n", title);
    fputs("| # | 访问页 | 结果 | 被淘汰页 | 页框（0..末） | 引用位（0..末） | 指针（前→后） | 累计缺页 |\n", f);
    fputs("|:--:|:--:|:--:|:--:|:--|:--|:--:|:--:|\n", f);
    for (int s = 0; s < t->n; s++) {
        const StepRec *r = &t->steps[s];
        fprintf(f, "| %d | %d | %s | ", r->step, r->page, result_cn(r->result));
        if (r->evicted == NO_PAGE) fputs("—", f); else fprintf(f, "%d", r->evicted);
        fputs(" | ", f); put_frames(f, r, t->nframes);
        fputs(" | ", f); put_bits(f, r, t->nframes);
        fprintf(f, " | %d→%d | %d |\n", r->pointer_before, r->pointer_after, r->fault_so_far);
    }
    fprintf(f, "\n> Clock：序列长度 %d，页框数 %d，缺页 **%d** 次，命中 %d 次，缺页率 **%.1f%%**。\n\n",
            t->n, t->nframes, t->faults, t->hits,
            t->n ? 100.0 * t->faults / t->n : 0.0);
}

void write_clock_trace_csv(FILE *f, const Trace *t, const char *seq_name)
{
    fprintf(f, "seq,algo,nframes,step,page,result,evicted,evicted_slot,pointer_before,pointer_after");
    for (int i = 0; i < t->nframes; i++) fprintf(f, ",frame%d,refbit%d", i, i);
    fputs(",faults_so_far\n", f);
    for (int s = 0; s < t->n; s++) {
        const StepRec *r = &t->steps[s];
        fprintf(f, "%s,%s,%d,%d,%d,%d,%d,%d,%d,%d",
                seq_name, t->algo, t->nframes, r->step, r->page, (int)r->result,
                r->evicted, r->evicted_slot, r->pointer_before, r->pointer_after);
        for (int i = 0; i < t->nframes; i++) fprintf(f, ",%d,%d", r->slots[i], r->reference_bits[i]);
        fprintf(f, ",%d\n", r->fault_so_far);
    }
}
