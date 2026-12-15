# -*- coding: utf-8 -*-
"""整合正确性交叉核验：合并工程导出的 traces_all.csv 必须与三位成员
各自原始交付的 CSV 逐行一致（页框、淘汰页、结果、累计缺页全部对得上）。"""
import csv, io, os, sys

BASE = r"C:\Users\houca\Desktop\操作系统"
# 本脚本在 tools/ 下，整合工程的 out/ 在上一级
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MINE = os.path.join(ROOT, "out", "traces_all.csv")

def read_csv(path):
    with io.open(path, encoding="utf-8-sig", newline="") as f:
        return list(csv.DictReader(f))

def key(seq, algo, nf, step):
    return (seq, algo, int(nf), int(step))

def index(rows, seqmap=None, algo=None):
    out = {}
    for r in rows:
        seq = r["seq"]
        if seqmap is not None:
            if seq not in seqmap:
                continue
            seq = seqmap[seq]
        if algo and r["algo"] != algo:
            continue
        out[key(seq, r["algo"], r["nframes"], r["step"])] = r
    return out

def norm_frames(r, nf):
    return [int(r["frame%d" % i]) for i in range(int(nf))]

mine = index(read_csv(MINE))

def compare(name, other_rows, seqmap, algo, check_frames=True, check_bits=False):
    other = index(other_rows, seqmap, algo)
    common = [k for k in other if k in mine]
    if not common:
        print("!! %s: 没有可比较的公共行" % name)
        return 1
    bad = 0
    for k in common:
        a, b = other[k], mine[k]
        nf = int(a["nframes"])
        checks = [
            ("result", a["result"], b["result"]),
            ("evicted", a["evicted"], b["evicted"]),
            ("evicted_slot", a["evicted_slot"], b["evicted_slot"]),
            ("faults_so_far", a["faults_so_far"], b["faults_so_far"]),
        ]
        if check_frames:
            checks.append(("frames", norm_frames(a, nf), norm_frames(b, nf)))
        if check_bits:
            checks.append(("refbits", [int(a["refbit%d" % i]) for i in range(nf)],
                                      [int(b["refbit%d" % i]) for i in range(nf)]))
            checks.append(("pointer", (a["pointer_before"], a["pointer_after"]),
                                      (b["pointer_before"], b["pointer_after"])))
        for field, x, y in checks:
            if x != y:
                if bad < 6:
                    print("  !! %s %s %s 第 %s 步 %s: 原始=%s 整合=%s"
                          % (name, k[0], k[2], k[3], field, x, y))
                bad += 1
    print("%-28s 比较 %3d 行 × 3 框? %s -> %s"
          % (name, len(common), "是" if check_frames else "",
             "全部一致" if bad == 0 else "%d 处不一致" % bad))
    return bad

total = 0

# 成员一：FIFO（S1~S5 × 2~5 框）
# 注意：成员一原始 traces_fifo.csv 的表头固定写 8 个 frame 列，数据行却只写 nframes 列，
# 且 order 字段没有加引号（含逗号），所以不能用 csv.DictReader 按列名解析，只能按位置取。
def read_fifo_positional(path):
    rows = list(csv.reader(io.open(path, encoding="utf-8-sig", newline="")))
    out = []
    for r in rows:
        if not r or r[0] == "seq":
            continue
        nf = int(r[2])
        if len(r) < 8 + nf + 2:
            continue
        out.append({
            "seq": r[0], "algo": r[1], "nframes": nf, "step": r[3],
            "result": r[5], "evicted": r[6], "evicted_slot": r[7],
            "frames": [int(x) for x in r[8:8 + nf]],
            "faults": int(r[-1]),
        })
    return out

def compare_fifo():
    src = read_fifo_positional(os.path.join(BASE, "1", "os-paging", "out", "traces_fifo.csv"))
    bad = rows = 0
    for r in src:
        k = key(r["seq"], "FIFO", r["nframes"], r["step"])
        if k not in mine:
            continue
        m = mine[k]
        rows += 1
        nf = r["nframes"]
        same = (r["result"] == m["result"] and r["evicted"] == m["evicted"]
                and r["evicted_slot"] == m["evicted_slot"]
                and r["frames"] == norm_frames(m, nf)
                and r["faults"] == int(m["faults_so_far"]))
        if not same:
            if bad < 5:
                print("  !! FIFO %s %s框 第 %s 步: 原始=%s 整合=%s"
                      % (k[0], nf, k[3], r, {kk: m[kk] for kk in
                         ("result", "evicted", "evicted_slot", "faults_so_far")}))
            bad += 1
    print("%-28s 比较 %3d 行 -> %s" % ("成员一 FIFO（原始 traces_fifo.csv）", rows,
          "全部一致" if bad == 0 else "%d 处不一致" % bad))
    return bad

total += compare_fifo()

# 成员二：LRU（S1~S5 × 2~5 框）
# 成员二的序列名带页框数后缀（S1_cycle_2f），统一去掉后再比
import re as _re
def read_lru():
    rows = read_csv(os.path.join(BASE, "2", "os-paging-lru", "out", "traces_lru.csv"))
    for r in rows:
        r["seq"] = _re.sub(r"_\d+f$", "", r["seq"])
    return rows

total += compare("成员二 LRU（原始 traces_lru.csv）", read_lru(), None, "LRU")

# 成员三：Clock（仅 3 框，序列名 short/all_one/cycle/local/scan）
cmap = {"short": "S4_short", "cycle": "S1_cycle", "local": "S2_local", "scan": "S3_scan"}
total += compare("成员三 Clock（原始 traces_clock.csv）",
                 read_csv(os.path.join(BASE, "3", "3", "os-paging-clock", "out", "traces_clock.csv")),
                 cmap, "Clock", check_bits=True)

# all_one 序列不在我的 S1~S5 导出里，单独用 04_clock_rules.md 的边界案例核对
print("\n合计不一致项：%d" % total)
sys.exit(1 if total else 0)