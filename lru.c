/* =====================================================================
 * lru.c — 成员二交付物：LRU（最近最少使用）页面置换
 *
 * 规则（写报告时照抄，编号与源码注释一致）：
 *   ① 初始：页框全空，每个页框的"最近使用时刻" last[] 为 -1，逻辑时钟 tick=0。
 *   ② 命中：把命中页框的 last 更新为 ++tick（刷新最近性），页框内容不变。
 *      —— 这一行就是 LRU 与 FIFO 的唯一区别：FIFO 命中时什么都不做。
 *   ③ 缺页且有空闲框：装入编号最小的空闲框，last = ++tick，不淘汰任何页。
 *   ④ 缺页且无空闲框：在已占用页框中选 last 最小者（最久未使用）淘汰，
 *      新页占用同一页框，last = ++tick。
 *   ⑤ 轨迹里的 order[] 按 last 从小到大排列（最久未使用 → 最近使用），
 *      因此队首就是"下一个被淘汰者"，与 FIFO 队列的展示方式一致，便于对照。
 *
 * 实现的取舍：
 *   - 用"逻辑时钟"而不是维护一条链表：每次访问 tick 加一，比较 last 即可，
 *     代码短、不会出现链表指针错误；代价是 O(页框数) 扫描，页框数 ≤ 8 可忽略。
 *   - 真机上的 LRU 需要硬件记录访问时间（或近似实现如 Clock），
 *     本模拟器直接使用访问序号，属于"理想 LRU"，报告中会写明这一边界。
 * ===================================================================== */
#include "paging.h"

/* 按最近使用时刻升序（最久→最近）生成 order[]，供表格展示"下一个淘汰者" */
static void build_recency_order(const int *slot, const int *last,
                                int nframes, int *order, int *order_len)
{
    int len = 0;

    for (int i = 0; i < nframes; i++) {
        if (slot[i] == NO_PAGE) continue;
        /* 插入排序：last 越小越靠前；相同不可能出现（tick 唯一） */
        int pos = len;
        while (pos > 0 && last[order[pos - 1]] > last[i]) {
            order[pos] = order[pos - 1];
            pos--;
        }
        order[pos] = i;
        len++;
    }
    *order_len = len;
}

void trace_lru(const int *refs, int n, int nframes, Trace *t)
{
    int slot[MAX_FRAMES];
    int last[MAX_FRAMES];
    int tick = 0;
    int faults = 0, hits = 0;

    for (int i = 0; i < nframes; i++) {
        slot[i] = NO_PAGE;
        last[i] = -1;
    }

    t->algo    = "LRU";
    t->nframes = nframes;
    t->n       = n;

    for (int s = 0; s < n; s++) {
        StepRec *r = &t->steps[s];
        const int page = refs[s];
        int hit_at = NO_PAGE;
        int evicted = NO_PAGE;
        int victim  = NO_PAGE;

        r->step = s + 1;
        r->page = page;

        /* --- 查是否命中 --- */
        for (int i = 0; i < nframes; i++)
            if (slot[i] == page) { hit_at = i; break; }

        if (hit_at != NO_PAGE) {
            /* 规则②：命中必须刷新最近性，否则退化成 FIFO */
            last[hit_at] = ++tick;
            hits++;
            r->result = R_HIT;
        } else {
            faults++;
            int free_frame = -1;
            for (int i = 0; i < nframes; i++)
                if (slot[i] == NO_PAGE) { free_frame = i; break; }

            if (free_frame >= 0) {
                /* 规则③：有空闲框，直接装入，不淘汰 */
                slot[free_frame] = page;
                last[free_frame] = ++tick;
                r->result = R_LOAD;
            } else {
                /* 规则④：淘汰 last 最小的页框（最久未使用） */
                victim = 0;
                for (int i = 1; i < nframes; i++)
                    if (last[i] < last[victim]) victim = i;
                evicted = slot[victim];
                slot[victim] = page;
                last[victim] = ++tick;
                r->result = R_EVICT;
            }
        }

        /* --- 记录访问后的完整快照 --- */
        r->evicted      = evicted;
        r->evicted_slot = victim;          /* 仅淘汰时有意义；装入为 NO_PAGE */
        r->fault_so_far = faults;
        build_recency_order(slot, last, nframes, r->order, &r->order_len);

        /* LRU 不使用 Clock 的引用位/指针，统一填哨兵值 */
        r->pointer_before = NO_PAGE;
        r->pointer_after  = NO_PAGE;
        for (int i = 0; i < nframes; i++) {
            r->slots[i] = slot[i];
            r->reference_bits[i] = NO_PAGE;
        }
    }

    t->faults = faults;
    t->hits   = hits;
}