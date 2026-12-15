/* =====================================================================
 * 新算法接入模板（skeleton/algo_template.c）
 *
 * 这个文件不在编译列表里，是给你抄的起点，不是最终交付物。
 * 它实现了一个「永远淘汰编号最小的已占用页框」的傻瓜算法 trace_demo()，
 * 结构完全符合契约、能通过 check_contract 的结构检查，
 * 你只要把【TODO 1】【TODO 2】【TODO 3】三处换成自己的规则就行。
 *
 * 使用步骤（详见根目录《接口契约.md》）：
 *   1. 复制成 myalgo.c，把 trace_demo / "Demo" 全局替换成你的名字（如 trace_opt / "OPT"）
 *   2. 把三个 TODO 换成你的置换规则
 *   3. 在 paging.h 加一行声明；在 fifo.c 的 trace_run() 加一段分支
 *   4. gcc ... && ./check_contract.exe OPT   ← 必须「通过」才能交给成员五
 *   5. 只把 myalgo.c + 3~5 行规则说明交出去，不要改 main.c / README / paging.h 的结构
 *
 * 禁止事项（改了会让整合失败）：
 *   - 不要改 StepRec / Trace 的字段名、增删字段
 *   - 不要在这个文件里写 main()
 *   - 不要修改其它成员的文件
 * ===================================================================== */
#include "paging.h"

/* 你的算法名：必须和 trace_run() 里分派的字符串一致（大小写不敏感） */
#define MY_ALGO_NAME "Demo"

void trace_demo(const int *refs, int n, int nframes, Trace *t)
{
    int slot[MAX_FRAMES];   /* 页框内容，下标 = 页框号 */
    int ord[MAX_FRAMES];    /* 淘汰顺序：ord[0] 是下一个被淘汰的框 */
    int ordlen = 0;
    int faults = 0, hits = 0;

    for (int i = 0; i < nframes; i++) slot[i] = NO_PAGE;

    t->algo    = MY_ALGO_NAME;   /* 必须如实填，check_contract 第一条就查这个 */
    t->nframes = nframes;
    t->n       = n;

    for (int s = 0; s < n; s++) {
        StepRec *r = &t->steps[s];
        const int page = refs[s];
        int hit_at = NO_PAGE;
        int victim = NO_PAGE;
        int evicted = NO_PAGE;

        r->step = s + 1;
        r->page = page;

        /* ---- 查是否命中 ---- */
        for (int i = 0; i < nframes; i++)
            if (slot[i] == page) { hit_at = i; break; }

        if (hit_at != NO_PAGE) {
            /* 命中：页框内容一个都不能动，evicted / evicted_slot 填 NO_PAGE */
            hits++;
            r->result = R_HIT;
            /* 【TODO 1】如果你需要记录"最近使用"，在这里更新你自己的簿记；
             *          不要改 slot[]。LRU 就是漏了这一步才退化成 FIFO。 */
        } else {
            faults++;
            int free_frame = -1;
            for (int i = 0; i < nframes; i++)
                if (slot[i] == NO_PAGE) { free_frame = i; break; }

            if (free_frame >= 0) {
                /* 装入空框：契约要求选【编号最小】的空闲框 */
                slot[free_frame] = page;
                victim = free_frame;
                r->result = R_LOAD;
                /* 【TODO 2】把 free_frame 记进你的簿记（队列尾 / 最近时刻 / 指针前移） */
            } else {
                /* 淘汰：选谁由你的规则决定，但必须和下面的 order[0] 对得上 */
                /* 【TODO 3】改这一行就是改算法。
                 * 这里演示"永远淘汰 0 号框"，与下面 order[] 按页框号升序排列自洽：
                 * order[0] = 0 号框 = 被淘汰的框，第 10 条不变量正好对上。 */
                victim = 0;

                evicted = slot[victim];
                slot[victim] = page;
                r->result = R_EVICT;
            }
        }

        /* ---- 统一的快照填写（这部分照抄，不要省字段） ---- */
        r->evicted      = evicted;
        r->evicted_slot = victim;
        r->fault_so_far = faults;

        /* order[]：从"下一个要被淘汰"到"最不该淘汰"，存页框号，只含已占用框。
         * 这里演示"按页框号从小到大"，你的规则是什么就按什么排。
         * 硬性要求：淘汰时被选的框必须等于上一步的 order[0]。 */
        ordlen = 0;
        for (int i = 0; i < nframes; i++)
            if (slot[i] != NO_PAGE) ord[ordlen++] = i;

        r->order_len = ordlen;
        for (int i = 0; i < nframes; i++) {
            r->slots[i] = slot[i];
            r->order[i] = (i < ordlen) ? ord[i] : NO_PAGE;
            /* 不使用 Clock 的字段时必须写哨兵值，否则契约第 12 条不过 */
            r->reference_bits[i] = NO_PAGE;
        }
        r->pointer_before = NO_PAGE;
        r->pointer_after  = NO_PAGE;
    }

    t->faults = faults;
    t->hits   = hits;
}

/* =====================================================================
 * 自检清单（交出去之前逐条打勾）
 *
 *   [ ] 编译无警告：gcc -std=c11 -Wall -Wextra -I. -c myalgo.c
 *   [ ] 已把 4 处样例数值改成自己的：短例、Belady、S1/S2/S3 的缺页数
 *   [ ] ./check_contract.exe 你的算法名  → 退出码 0、结构不变量全过
 *   [ ] 命中时不改页框内容；淘汰时只改被淘汰那一个框
 *   [ ] 非 Clock 算法：reference_bits / pointer_* 全填 NO_PAGE
 *   [ ] 只交 myalgo.c，不碰 main.c / paging.h 的结构 / 其它成员的 .c
 * ===================================================================== */