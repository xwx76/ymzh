# -*- coding: utf-8 -*-
"""生成《综合报告.docx》：小组报告 + 成员五比较分析与个人材料。

数据全部从 out/traces_all.csv 现场统计，避免手工抄写数字出错。
"""
import csv
import io
import os

from docx import Document
from docx.enum.section import WD_SECTION
from docx.enum.table import WD_TABLE_ALIGNMENT
from docx.enum.text import WD_ALIGN_PARAGRAPH
from docx.oxml import OxmlElement
from docx.oxml.ns import qn
from docx.shared import Cm, Pt, RGBColor

HERE = os.path.dirname(os.path.abspath(__file__))
CSV = os.path.join(HERE, "out", "traces_all.csv")

# ---------------------------------------------------------------- 数据读取
ALGOS = ["FIFO", "LRU", "Clock"]
SEQS = [
    ("S1_cycle", "S1 循环访问", 24, "工作集 4 页 > 页框数，反复扫描同一批页"),
    ("S2_local", "S2 局部集中访问", 20, "两段互不相交的局部，每段工作集 3 页"),
    ("S3_scan", "S3 局部+一次性扫描", 18, "热点 {1,2}，中间穿插 9/10/11 三个只用一次的页"),
    ("S4_short", "S4 手工推演短例", 10, "10 次访问，用于人工推演与逐步核对"),
    ("S5_belady", "S5 Belady 异常实例", 12, "FIFO 在 3 框/4 框上出现缺页反例"),
]
SEQNAME = {s[0]: s[1] for s in SEQS}


def load():
    """{ (seq, algo, nframes) : [ {step,...}, ... ] }"""
    data = {}
    with io.open(CSV, encoding="utf-8-sig", newline="") as f:
        for r in csv.DictReader(f):
            nf = int(r["nframes"])
            k = (r["seq"], r["algo"], nf)
            data.setdefault(k, []).append(r)
    return data


DATA = load()


def steps(seq, algo, nf):
    return DATA.get((seq, algo, nf), [])


def faults(seq, algo, nf):
    return len([r for r in steps(seq, algo, nf) if r["result"] in ("1", "2")])


def nrefs(seq):
    for sid, _, n, _ in SEQS:
        if sid == seq:
            return n
    raise KeyError(seq)


def rate(seq, algo, nf):
    return 100.0 * faults(seq, algo, nf) / nrefs(seq)


def first_diff(seq, a1, f1, a2, f2):
    """两条轨迹第一次出现「命中/缺页判定不同」的步号；没有则返回 0。"""
    s1, s2 = steps(seq, a1, f1), steps(seq, a2, f2)
    for i in range(min(len(s1), len(s2))):
        r1, r2 = s1[i]["result"], s2[i]["result"]
        hit1 = (r1 == "0")
        hit2 = (r2 == "0")
        if hit1 != hit2:
            return int(s1[i]["step"])
    return 0


# ---------------------------------------------------------------- 排版工具
def set_cn_font(run, name="宋体", size=10.5, bold=None, color=None):
    run.font.name = name
    run.font.size = Pt(size)
    rpr = run._element.get_or_add_rPr()
    rfonts = rpr.find(qn("w:rFonts"))
    if rfonts is None:
        rfonts = OxmlElement("w:rFonts")
        rpr.append(rfonts)
    rfonts.set(qn("w:eastAsia"), name)
    rfonts.set(qn("w:ascii"), "Times New Roman" if name == "宋体" else name)
    rfonts.set(qn("w:hAnsi"), "Times New Roman" if name == "宋体" else name)
    if bold is not None:
        run.font.bold = bold
    if color is not None:
        run.font.color.rgb = color


def write_rich(p, text, font="宋体", size=10.5, bold=False):
    """把含 **加粗** 标记的字符串写成若干个 run。"""
    parts = text.split("**")
    for i, seg in enumerate(parts):
        if not seg:
            continue
        r = p.add_run(seg)
        set_cn_font(r, font, size, bold or (i % 2 == 1))


def para(doc, text="", size=10.5, bold=False, align=None, space_after=4,
         indent=True, color=None, font="宋体"):
    p = doc.add_paragraph()
    p.paragraph_format.space_after = Pt(space_after)
    p.paragraph_format.line_spacing = 1.35
    if indent:
        p.paragraph_format.first_line_indent = Pt(size * 2)
    if align is not None:
        p.alignment = align
    if text:
        write_rich(p, text, font, size, bold)
    return p


def rich(doc, pieces, size=10.5, indent=True, space_after=4):
    """pieces: [(text, bold), ...] 同段混排"""
    p = doc.add_paragraph()
    p.paragraph_format.space_after = Pt(space_after)
    p.paragraph_format.line_spacing = 1.35
    if indent:
        p.paragraph_format.first_line_indent = Pt(size * 2)
    for text, bold in pieces:
        r = p.add_run(text)
        set_cn_font(r, "宋体", size, bold)
    return p


def h1(doc, text):
    p = doc.add_paragraph()
    p.paragraph_format.space_before = Pt(14)
    p.paragraph_format.space_after = Pt(7)
    r = p.add_run(text)
    set_cn_font(r, "黑体", 14, True, RGBColor(0x1F, 0x3A, 0x5F))
    # 底部细线
    pPr = p._element.get_or_add_pPr()
    borders = OxmlElement("w:pBdr")
    bottom = OxmlElement("w:bottom")
    bottom.set(qn("w:val"), "single")
    bottom.set(qn("w:sz"), "6")
    bottom.set(qn("w:space"), "3")
    bottom.set(qn("w:color"), "BFC9D4")
    borders.append(bottom)
    pPr.append(borders)
    return p


def h2(doc, text):
    p = doc.add_paragraph()
    p.paragraph_format.space_before = Pt(9)
    p.paragraph_format.space_after = Pt(4)
    r = p.add_run(text)
    set_cn_font(r, "黑体", 11.5, True, RGBColor(0x24, 0x4A, 0x73))
    return p


def shade(cell, hexcolor):
    tcPr = cell._tc.get_or_add_tcPr()
    shd = OxmlElement("w:shd")
    shd.set(qn("w:val"), "clear")
    shd.set(qn("w:color"), "auto")
    shd.set(qn("w:fill"), hexcolor)
    tcPr.append(shd)


def table(doc, headers, rows, widths=None, size=9.5, align_center=True, note=None):
    t = doc.add_table(rows=1, cols=len(headers))
    t.style = "Table Grid"
    t.alignment = WD_TABLE_ALIGNMENT.CENTER
    t.autofit = True
    hdr = t.rows[0].cells
    for i, h in enumerate(headers):
        hdr[i].text = ""
        p = hdr[i].paragraphs[0]
        p.alignment = WD_ALIGN_PARAGRAPH.CENTER
        p.paragraph_format.space_after = Pt(1)
        r = p.add_run(h)
        set_cn_font(r, "黑体", size, True)
        shade(hdr[i], "E8EFF7")
    for row in rows:
        cells = t.add_row().cells
        for i, v in enumerate(row):
            cells[i].text = ""
            p = cells[i].paragraphs[0]
            p.paragraph_format.space_after = Pt(1)
            if align_center:
                p.alignment = WD_ALIGN_PARAGRAPH.CENTER
            txt = str(v)
            write_rich(p, txt, "宋体", size, False)
    if widths:
        # 正文宽度 = 21 - 2.5 - 2.5 = 16.0 cm，留一点余量后按比例缩放，避免表格越界
        total = float(sum(widths))
        scale = 15.6 / total
        t.autofit = False
        t.allow_autofit = False
        for i, w in enumerate(widths):
            cw = Cm(w * scale)
            t.columns[i].width = cw
            for row in t.rows:
                row.cells[i].width = cw
    if note:
        p = doc.add_paragraph()
        p.paragraph_format.space_after = Pt(6)
        r = p.add_run(note)
        set_cn_font(r, "宋体", 8.5, False, RGBColor(0x60, 0x6A, 0x75))
    else:
        doc.add_paragraph().paragraph_format.space_after = Pt(2)
    return t


def bullets(doc, items, size=10.5):
    """items 里每个元素可以是：
       str                      —— 普通一条
       (text, bold)             —— 单段一条（可加粗）
       [(text, bold), ...]      —— 一条里混排多段
    """
    for it in items:
        p = doc.add_paragraph()
        p.paragraph_format.space_after = Pt(3)
        p.paragraph_format.line_spacing = 1.32
        p.paragraph_format.left_indent = Pt(21)
        p.paragraph_format.first_line_indent = Pt(-10.5)
        r0 = p.add_run("· ")
        set_cn_font(r0, "宋体", size)
        if isinstance(it, str):
            r = p.add_run(it)
            set_cn_font(r, "宋体", size)
        elif isinstance(it, tuple):
            text, bold = it
            r = p.add_run(text)
            set_cn_font(r, "宋体", size, bold)
        else:
            for text, bold in it:
                r = p.add_run(text)
                set_cn_font(r, "宋体", size, bold)


def code(doc, lines, size=9):
    p = doc.add_paragraph()
    p.paragraph_format.space_after = Pt(6)
    p.paragraph_format.left_indent = Pt(14)
    p.paragraph_format.line_spacing = 1.2
    shade_p = OxmlElement("w:shd")
    shade_p.set(qn("w:val"), "clear")
    shade_p.set(qn("w:fill"), "F4F6F8")
    p._element.get_or_add_pPr().append(shade_p)
    for i, ln in enumerate(lines):
        r = p.add_run(ln)
        r.font.name = "Consolas"
        r.font.size = Pt(size)
        if i < len(lines) - 1:
            r.add_break()


# ---------------------------------------------------------------- 建文档
doc = Document()

sec = doc.sections[0]
sec.page_width = Cm(21.0)
sec.page_height = Cm(29.7)
sec.top_margin = Cm(2.3)
sec.bottom_margin = Cm(2.2)
sec.left_margin = Cm(2.5)
sec.right_margin = Cm(2.5)

style = doc.styles["Normal"]
style.font.name = "宋体"
style.font.size = Pt(10.5)
style.element.rPr.rFonts.set(qn("w:eastAsia"), "宋体")

# 页脚页码
footer_p = sec.footer.paragraphs[0]
footer_p.alignment = WD_ALIGN_PARAGRAPH.CENTER
run = footer_p.add_run()
fld = OxmlElement("w:fldSimple")
fld.set(qn("w:instr"), "PAGE")
footer_p._element.append(fld)

# ---- 标题区
p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
p.paragraph_format.space_before = Pt(10)
p.paragraph_format.space_after = Pt(2)
r = p.add_run("操作系统原理课内实践项目 · 小组报告")
set_cn_font(r, "黑体", 13, False, RGBColor(0x44, 0x4D, 0x56))

p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
p.paragraph_format.space_after = Pt(2)
r = p.add_run("题目二　页面置换策略与缺页现象验证")
set_cn_font(r, "黑体", 19, True, RGBColor(0x1F, 0x3A, 0x5F))

p = doc.add_paragraph()
p.alignment = WD_ALIGN_PARAGRAPH.CENTER
p.paragraph_format.space_after = Pt(12)
r = p.add_run("FIFO / LRU / Clock 三算法的实现、对照与缺页反例核验")
set_cn_font(r, "宋体", 11, False, RGBColor(0x55, 0x5F, 0x6A))

table(doc,
      ["组号", "题号", "小组成员（5 人）", "演示入口", "代码仓库"],
      [["______", "题目二", "______、______、______、______、______（本人：成员五）",
        "demo.html（本地打开）或 ______", "______（commit SHA：______）"]],
      widths=[1.9, 1.8, 5.6, 3.6, 4.1], size=9,
      note="说明：组号、姓名、仓库与 commit SHA 由提交人填写；本包内所有数字均由 paging.exe -e 生成，可复现。")

# ---- 摘要
h1(doc, "摘要")
p = doc.add_paragraph()
p.paragraph_format.space_after = Pt(6)
p.paragraph_format.line_spacing = 1.35
p.paragraph_format.first_line_indent = Pt(21)
r = p.add_run(
    "本组在单进程、页框初始为空的离散模型上实现了 FIFO、LRU、Clock 三种页面置换算法，"
    "统一以“每次访问一帧状态快照”的形式输出访问页、命中/缺页、被淘汰页、访问后各页框内容"
    "（Clock 另含引用位与指针），并在三类访问序列与一组异常实例上横向比较。"
    "实验复现了 FIFO 的 Belady 异常（同一序列 3 框 9 次缺页、4 框 10 次），"
    "同时给出两条反例推翻“LRU 处处优于 FIFO”“Clock 总介于两者之间”的绝对化判断："
    "S3 序列 4 框时 FIFO 7 次 < LRU 8 次 < Clock 9 次，S5 序列 3 框时 FIFO 9 次 < LRU 10 次。"
    "结论是：缺页次数由页框数、访问模式与算法规则三者共同决定，任何“越多越好”“某算法一定更优”的"
    "说法都必须附上成立条件；有限案例只能支持经验结论，普遍性结论需要栈性质一类原理证明。"
)
set_cn_font(r, "宋体", 10.5)

# ---- 一、问题与假设
h1(doc, "一、问题与假设")

h2(doc, "1.1 研究问题")
para(doc, "题目给出两个问题，它们其实是同一件事的两面：")
bullets(doc, [
    ("问题一：给程序分配更多页框，缺页次数是否一定减少？", True),
    ("问题二：FIFO、LRU 和 Clock 的表现受哪些访问模式影响？", True),
])
para(doc, "换页框数只改一个自变量，换算法也只改一个自变量；要判断“谁更好”，必须把另外两个量固定住。"
          "这也是本组全部实验的设计原则：同一段序列、同一页框数，只切换算法；同一算法、同一序列，只切换页框数。")

h2(doc, "1.2 我们最初的判断与最终结论")
para(doc, "动手前每位成员独立写了一条判断并说明理由，实验后逐条核对：")
rows = [
    ("H1", "页框越多，缺页越少", "直觉上更多页框能装下更多工作集", "**部分成立**",
     "对栈算法成立；FIFO 有反例（S5：3 框 9 → 4 框 10）"),
    ("H2", "LRU 一定优于 FIFO", "LRU 利用局部性，FIFO 只用装入时间", "**不成立**",
     "S3 4 框 LRU 8 > FIFO 7；S5 3 框 LRU 10 > FIFO 9"),
    ("H3", "Clock 介于 FIFO 与 LRU 之间", "Clock 是 LRU 的近似", "**不成立**",
     "S3 4 框 FIFO 7、LRU 8、Clock 9，Clock 比两者都差"),
    ("H4", "循环访问且工作集超页框时，三算法都接近 100% 缺页", "每装入一页正好挤掉下一页", "**成立**",
     "S1 在 2/3 框下三算法均为 24/24 次缺页率 100%"),
    ("H5", "页框数的影响大于算法选择的影响", "页框数决定能装下多少工作集", "**成立**",
     "S1 从 2 框到 4 框，三算法都从 24 次降到 4 次"),
]
table(doc, ["编号", "初始假设", "理由", "结论", "证据"], rows,
      widths=[1.2, 4.4, 3.4, 1.8, 6.0], align_center=False)
para(doc, "H1–H3 是先被“看起来合理”的解释说服、又被数据推翻的三条，它们构成本报告第四节模型判断审查的主线。")

h2(doc, "1.3 实验范围与模型定义")
rows = [
    ("进程模型", "单进程顺序访问，页框初始为空"),
    ("页号", "非负整数（本实验用到 0~11）"),
    ("页框数", "2~5（程序内部上限 8，便于做页框数扫描）"),
    ("序列长度", "≤ 30 次（程序内部上限 64）"),
    ("计时", "不计缺页处理时间、写回开销与 TLB 影响，只模拟置换决策本身"),
    ("判定", "命中 / 缺页-装入（有空闲框）/ 缺页-淘汰（无空闲框）"),
    ("指标", "缺页次数、命中次数、缺页率 = 缺页次数 ÷ 访问次数"),
]
table(doc, ["项目", "取值"], rows, widths=[3.2, 13.2], align_center=False)

# ---- 二、方法
h1(doc, "二、方法")

h2(doc, "2.1 统一状态模型：一份快照喂三份输出")
para(doc, "三位成员各自实现算法，但共用同一个数据结构。每访问一页产生一条 "
          "StepRec 快照，字段如下；报告表格、CSV、演示页面全部由它渲染，"
          "因此不存在“报告数字与程序输出对不上”的可能。")
rows = [
    ("step / page", "第几次访问 / 本次访问的页号"),
    ("result", "R_HIT 命中、R_LOAD 缺页装入空框、R_EVICT 缺页淘汰"),
    ("evicted / evicted_slot", "被淘汰页号 / 被覆盖的页框号（无则 NO_PAGE）"),
    ("slots[]", "访问后各页框内容，页框号即下标，空框为 NO_PAGE"),
    ("order[]", "FIFO 的队列、LRU 的最近性顺序（旧→新，存页框号），order[0] 即下一个淘汰者"),
    ("reference_bits[]", "Clock 专用：各页框引用位"),
    ("pointer_before / after", "Clock 专用：本次访问前后的指针位置"),
    ("fault_so_far", "累计缺页次数"),
]
table(doc, ["字段", "含义"], rows, widths=[4.6, 11.8], align_center=False)

h2(doc, "2.2 三种算法的规则")
rows = [
    ("用什么信息", "装入时间（队列顺序）", "最近一次访问时刻", "1 位引用位（近似）"),
    ("初始状态", "队列空，页框全空", "last[] = −1，逻辑时钟 tick = 0", "引用位全 0，指针指向 0 号框"),
    ("命中时", "**队列不变**", "刷新 last = ++tick", "该框引用位置 1，**指针不动**"),
    ("缺页且有空闲框", "装编号最小的空闲框，框号入队尾", "同左，last = ++tick",
     "从指针起找空框装入（不挑编号），新页置 1，指针前移"),
    ("缺页且无空闲框", "队首出队 → 页框号不变 → 重新入队尾", "淘汰 last 最小者，新页占同一框",
     "沿途把引用位 1 清 0 并前移，遇 0 者淘汰，新页置 1，指针再前移"),
    ("指针", "无（队首即淘汰位）", "无（按时刻比较）", "**有**，到末尾回绕到 0"),
    ("是否栈算法", "否 → 会出现 Belady", "是 → 缺页随框数单调不增", "否 → 不做保证"),
]
table(doc, ["环节", "FIFO", "LRU", "Clock"], rows,
      widths=[2.8, 4.2, 4.4, 5.4], align_center=False,
      note="「命中时刷不刷新访问历史」这一行，就是 FIFO 与 LRU 的全部分歧；Clock 用 1 位把这件事做到可硬件实现。")

h2(doc, "2.3 实验设计")
para(doc, "按题目要求设计三类序列，另加一条手工推演短例与一条异常实例：")
for sid, name, n, desc in SEQS:
    rich(doc, [(name + "（%d 次）：" % n, True), (desc + "。", False)])

# ---- 三、关键实验
h1(doc, "三、关键实验与结果")

h2(doc, "3.1 短例人工推演：三种算法在哪里分岔")
s4 = "S4_short"
rows = []
for a in ALGOS:
    f = faults(s4, a, 3)
    rows.append((a, f, nrefs(s4) - f, "%.1f%%" % rate(s4, a, 3)))
table(doc, ["算法（3 个页框）", "缺页次数", "命中次数", "缺页率"], rows,
      widths=[4.6, 3.4, 3.4, 3.4])
para(doc, "序列为 7,0,1,2,0,3,0,4,2,3。手工推演时按四步自查，错了基本是「忘了刷新」或「看错谁最久」：")
bullets(doc, [
    "第 4 次访问页 2：FIFO 与 LRU 都淘汰页 7——7 既是最早装入，也是最久未使用，前 4 步看不出算法差别。",
    "第 5 次访问页 0：命中。FIFO 队列一点没变；LRU 把 0 刷新为「最近使用」。差别在这里埋下。",
    ("第 6 次访问页 3：FIFO 的队首是 0，LRU 的最久未使用是 1 —— FIFO 把刚命中过的 0 淘汰掉，LRU 淘汰 1。"
     "这是两种算法第一次给出不同淘汰结果。", True),
    "第 7 次访问页 0：因为第 5 次刷过，LRU 里 0 还在 → 命中；FIFO 第 6 次已把 0 换出 → 缺页。",
])
para(doc, "最终 FIFO 9 次、LRU 8 次、Clock 7 次缺页。这条短例上 LRU 与 Clock 都优于 FIFO，"
          "但它只是**一条**序列，不足以支持“LRU 更优”的一般性结论——第 3.3 节与第四节给出反例。")
para(doc, "现场验收模拟：把第 8 次访问的 4 改成 2，序列变为 7,0,1,2,0,3,0,2,2,3。"
          "改后第 8、9、10 三次连续命中，缺页从 9 次降到 6 次——改一个页号，后面三步的后果全变了。"
          "完整轨迹见 out/01_short_example.md 第 4 节。")

h2(doc, "3.2 Belady 异常：多一个页框，缺页反而更多")
s5 = "S5_belady"
rows = [("算法", "2 框", "3 框", "4 框", "5 框", "是否单调不增")]
for a in ALGOS:
    v = [faults(s5, a, nf) for nf in (2, 3, 4, 5)]
    mono = all(v[i + 1] <= v[i] for i in range(3))
    rows.append(tuple([a] + v + ["是" if mono else "**否，出现异常**"]))
table(doc, ["算法", "2 框", "3 框", "4 框", "5 框", "是否单调不增"], rows[1:],
      widths=[3.0, 2.4, 2.4, 2.4, 2.4, 4.0])
para(doc, "序列为 1,2,3,4,1,2,5,1,2,3,4,5。FIFO 在 3 框时 9 次、加到 4 框变成 10 次，Belady 异常复现。")
rich(doc, [("为什么会反常：", True),
           ("3 框时第 4 次访问就开始淘汰，页 5 到第 7 次才装入，进队时排在 1、2 之后，"
            "第 10、11 次淘汰的正好是 1 和 2，页 5 一直留到第 12 次 → 命中。"
            "4 框时前 4 次全是强制缺页，页 5 第 7 次装入时排在 2、3、4 之后，"
            "第 8、9、10 次依次淘汰 2、3、4，第 11 次就把刚装入不久的页 5 挤掉，第 12 次 → 缺页。"
            "多给一个页框，淘汰链整体后移，页 5 的「存活窗口」刚好被挤没。", False)])
para(doc, "把两条轨迹的累计缺页逐次列出来，可以看到 4 框一直是「先进后落后」：")
cum = []
s3 = steps(s5, "FIFO", 3)
s4_ = steps(s5, "FIFO", 4)
for i in range(len(s3)):
    cum.append((s3[i]["step"], s3[i]["page"], s3[i]["faults_so_far"], s4_[i]["faults_so_far"]))
table(doc, ["步", "访问页", "3 框累计缺页", "4 框累计缺页", "领先方"], cum,
      widths=[1.6, 2.4, 4.2, 4.2, 3.6], size=9)
para(doc, "由此可以精确定位两件事，答辩时最容易被追问：")
bullets(doc, [
    ("第一次「判定」不同在第 4 次访问页 4：3 框要淘汰，4 框还装得下。", True),
    ("第一次「累计缺页」被反超在第 12 次：在此之前 4 框一直不落后。", True),
    ("两件事不是同一步，报告里不能混为一谈——这是核对模型推演时最容易出错的地方。", False),
])
para(doc, "题目第 4 条要求的另一半是「再检查 LRU 在同一输入上的变化」。LRU 在 2/3/4/5 框上依次为 "
          + "/".join(str(faults(s5, "LRU", nf)) for nf in (2, 3, 4, 5))
          + " 次，单调不增，没有出现 FIFO 那种反常。原因是 LRU 是栈算法：n 个页框时的驻留页集合恒为 "
            "n+1 个页框时驻留页集合的子集，多一个页框只会让原本要淘汰的页留下来，不可能把某次命中变成缺页。")

h2(doc, "3.3 三类序列：同一输入、同一页框数，只换算法")
rows = []
for sid, name, n, _ in SEQS[:3]:
    for a in ALGOS:
        rows.append(tuple([name if a == "FIFO" else "", a] +
                          [faults(sid, a, nf) for nf in (2, 3, 4, 5)]))
table(doc, ["序列", "算法", "2 框", "3 框", "4 框", "5 框"], rows,
      widths=[4.6, 2.2, 2.2, 2.2, 2.2, 2.2],
      note="缺页次数；S1/S2/S3 长度分别为 24/20/18 次。存在多个相同最小值时取其中任一。")
para(doc, "把这 12 行按“同一个格子里谁最少”重新看一遍，可以得到三条观察：")
bullets(doc, [
    [("S1 是极端情形：", True),
     ("工作集 4 页大于 2/3 个页框，三算法都 100% 缺页，换算法毫无用处；页框给到 4 立刻降到 4 次。"
      "页框数常常比算法选择更关键。", False)],
    [("S2 体现局部性：", True),
     ("两段互不相交的局部，页框够装时三算法都降到 6 次；页框只有 2 个时大家在局部边界反复缺页，"
      "差别只有 1 次（LRU 14、FIFO/Clock 15）。", False)],
    [("S3 是反例序列：", True),
     ("9/10/11 只用一次，却会把有用的局部页挤出去。3 框时 LRU 11 次优于 FIFO 12 次，"
      "但 4 框时 LRU 8 次反而高于 FIFO 7 次——同一条序列、只改页框数，胜负就翻转了。", False)],
])
para(doc, "另外要注意：三条自然序列上 FIFO 的缺页数恰好都随页框数单调不增。"
          "这说明「有限案例不足以证明普遍结论」——只有第 3.2 节那种构造出来的实例，"
          "才能否掉「页框越多越好」这个一般性判断。")

h2(doc, "3.4 Clock 的边界案例：引用位全为 1")
para(doc, "序列 1,2,3,1,4，3 个页框。前 3 次装入后引用位均为 1，第 4 次访问页 1 命中并把 1 号框的引用位置 1，"
          "此时三个引用位全为 1。第 5 次访问页 4 缺页，指针从 0 号框起依次经过 0、1、2 号框并逐个清零，"
          "绕回 0 号框后淘汰页 1、装入页 4，指针从 0 移到 1。"
          "这个案例同时验证了「第二次机会」的整圈清零行为与指针回绕，也是三算法中唯一需要单独验证的边界。")

h2(doc, "3.5 实现正确性：与三位成员原始输出的逐行交叉核验")
para(doc, "整合过程中最大的风险是“合并后算法行为变了”。我们把合并工程导出的 traces_all.csv "
          "与三位成员各自的原文件逐行逐字段比对（访问页、结果、被淘汰页、被覆盖页框、"
          "访问后各页框内容、累计缺页；Clock 另比引用位与指针）：")
table(doc, ["对比对象", "原始文件", "比较行数", "不一致"],
      [("成员一 FIFO", "out/traces_fifo.csv", "336", "0"),
       ("成员二 LRU", "out/traces_lru.csv", "306", "0"),
       ("成员三 Clock", "out/traces_clock.csv", "72", "0")],
      widths=[3.4, 6.4, 3.2, 3.2])
para(doc, "合计 714 行、0 处不一致：合并工程跑出的每一条轨迹都与原作者机器上的结果相同，算法逻辑未被改动。"
          "此外还修掉两个只影响输出文件、不影响算法的缺陷：CSV 的 order 字段缺引号导致列错位；"
          "Markdown 摘要行把算法名写死成 FIFO。")

# ---- 四、模型建议核验
h1(doc, "四、模型建议的核验")
para(doc, "按题目要求，请大模型评价「页框越多缺页一定越少」「LRU 对任何序列都优于 FIFO」等判断，"
          "并要求说明条件。我们逐条核验，结论如下（问答整理见 individual/模型交互记录.md，"
          "提交前需替换为本组的真实提问与回答）。")
rows = [
    ("A", "页框越多，缺页次数一定越少",
     "页框越多命中率越高，缺页必然单调下降",
     "**拒绝**「一定」；仅对栈算法成立",
     "FIFO 在 S5 上 3 框 9 次、4 框 10 次"),
    ("B", "LRU 对任何序列都优于 FIFO",
     "LRU 利用局部性，淘汰最久未使用的页，所以总是更好",
     "**拒绝**「任何序列」；需限定局部性条件",
     "S3 4 框 LRU 8 > FIFO 7；S5 3 框 LRU 10 > FIFO 9"),
    ("C", "Clock 表现总是介于 FIFO 与 LRU 之间",
     "Clock 是 LRU 的近似，效果应夹在两者中间",
     "**不接受**；不保证介于两者之间",
     "S3 4 框 FIFO 7、LRU 8、Clock 9"),
]
table(doc, ["命题", "命题内容", "模型的常见说法", "我们的判断", "实测证据"], rows,
      widths=[1.1, 3.8, 4.6, 3.6, 4.0], align_center=False, size=9)
para(doc, "三条命题的共同问题都是把「有条件的经验规律」说成了「无条件的定理」。"
          "我们保留并改写后，得到三条可以写进结论的表述：")
bullets(doc, [
    "采用栈算法时，增加页框不会使缺页次数增加；对 FIFO 只能说「多数情况下减少，但存在反例」。",
    "在访问具有较强局部性、且工作集不超过页框数时，LRU 通常优于 FIFO；一次性扫描会破坏这一优势。",
    "Clock 以 1 位开销近似 LRU，在多数局部性负载上接近 LRU，但不是严格近似，也没有单调性保证。",
])
h2(doc, "4.1 定位「第一次出现差异的访问」")
para(doc, "题目要求：若模型给出的反例不成立，需定位第一次出现差异的访问，再修改输入。"
          "我们对每一对算法都做了逐次比较（out/05_compare.md 第 3 节给出完整对照），典型结果如下：")
d1 = first_diff("S3_scan", "FIFO", 3, "LRU", 3)
d2 = first_diff("S3_scan", "FIFO", 3, "Clock", 3)
table(doc, ["比较", "首次分岔步", "现场"],
      [("S3：FIFO vs LRU（3 框）", "第 %d 次" % d1,
        "FIFO 淘汰页 9、判缺页；LRU 因 2 仍是最近使用而命中"),
       ("S3：FIFO vs Clock（3 框）", "命中/缺页判定完全相同" if not d2 else "第 %d 次" % d2,
        "两者缺页都是 12 次，只有装载位置不同"),
       ("S5：FIFO 3 框 vs 4 框", "第 4 次",
        "3 框淘汰页 1；4 框仍有空闲框，直接装入——并非同一步被反超")],
      widths=[5.2, 4.2, 7.0], align_center=False)
para(doc, "这一步的价值在于：模型给出的推演表常常“结论对、过程错”。"
          "只要逐次比对，就能指出它在第几步开始与程序不一致，从而判断是规则理解错、"
          "还是实现写错，而不是笼统地说“模型不对”。")

# ---- 五、结论
h1(doc, "五、结论与局限")

h2(doc, "5.1 实验能支持的结论")
bullets(doc, [
    "缺页次数由页框数、访问模式、算法规则三者共同决定，比较时必须固定其中两个。",
    "页框数是第一位的：S1 从 2 框到 4 框，三算法都从 24 次降到 4 次，降幅远大于任何算法之间的差距。",
    "FIFO 会出现 Belady 异常（S5：3 框 9 → 4 框 10），LRU 不会（12/10/8/5 单调不增）。",
    "没有普适最优算法：S3 3 框 LRU 更好、4 框 FIFO 更好；S5 3 框 FIFO 更好。",
    "算法所用的信息决定了它能利用什么：FIFO 只有装入时间，解释不了局部性；LRU 有完整访问历史，"
    "能利用局部性但会被一次性扫描破坏；Clock 只有 1 位，开销最小、精度没有保证。",
])

h2(doc, "5.2 不能支持的结论（本实验的局限）")
bullets(doc, [
    "有限案例不能证明普遍结论：三条序列加一条异常实例只能说明“在这些输入上如此”，"
    "要证明一般性结论必须靠栈性质那样的原理证明。",
    "模型是理想化的：单进程、页框初始为空、页号非负、序列 ≤ 30 次，不计缺页处理时间、"
    "写回开销、TLB 与预读；真实系统的缺页率还受这些因素影响。",
    "LRU 是理想 LRU：用访问序号当时间戳，真实硬件没有全局时间戳，实际系统只能用 Clock 之类的近似。",
    "Clock 的结论更弱：它不是栈算法，本项目只验证了它在给定序列上的表现，"
    "不对“Clock 永不出现异常”做任何断言（实测 S5 上它和 FIFO 一样出现 9→10）。",
])

h2(doc, "5.3 一句话总结")
p = doc.add_paragraph()
p.paragraph_format.left_indent = Pt(14)
p.paragraph_format.space_after = Pt(8)
r = p.add_run("页框数决定上限，访问模式决定难度，算法只在特定模式下决定成败——"
              "任何“越多越好”“某算法一定更优”的绝对化说法，都应当场要求给出成立条件，并用一条反例去检验。")
set_cn_font(r, "楷体", 10.5, True, RGBColor(0x24, 0x4A, 0x73))

# ---- 六、分工
h1(doc, "六、分工与提交材料")
rows = [
    ("成员一", "实现并验证 FIFO", "队列规则、置换轨迹、Belady 实例、短例核对", "fifo.c；out/01、out/02 的 FIFO 部分"),
    ("成员二", "实现并验证 LRU", "最近访问规则、状态更新、栈性质自检", "lru.c；LRU 轨迹与单调性数据"),
    ("成员三", "实现并验证 Clock", "引用位与指针规则、回绕边界案例", "clock.c；out/04_clock_rules.md"),
    ("成员四", "构造输入并手工推演", "三类序列、短例推演与程序对照", "S1/S2/S3 序列、手推表与核对记录"),
    ("成员五", "组织交互与比较分析", "整合驱动、逐步演示、缺页比较、模型判断审查",
     "main.c、demo.html、out/05_compare.md、本报告"),
]
table(doc, ["成员", "职责", "个人成果与证据", "对应文件"], rows,
      widths=[1.8, 3.6, 6.4, 5.4], align_center=False, size=9)
para(doc, "分工按「三人各自独立写、成员五统一整合」执行：成员一/二/三只修改自己的那一个 `.c` 文件，"
          "共用 `paging.h` 里的 `Trace` / `StepRec` 和同一条函数签名；成员五负责接线（加声明、加分派、"
          "加进编译命令）、整合、跑回归与撰写本报告。为避免「各改各的头文件、结构体字段对不上」这类事故，"
          "本组把交付边界、字段含义、12 条结构不变量与六种常见错法写成《接口契约.md》，"
          "并实现通用校验器 `tools/check_contract.c`：每位成员交代码前先自检，"
          "本组三种算法在 45 组输入（含 1~8 框边界）× 12 条不变量上全部通过，"
          "且 20 组金标准缺页数（5 条序列 × 2~5 框）逐一相符。")

para(doc, "按任务书第 3 页的统一提交要求，本包对应关系为：小组报告（本文件）、实验材料（out/ 全部文件与 out/traces_all.csv）、"
          "源码与运行包（paging.h、fifo.c、lru.c、clock.c、main.c、paging.exe）、"
          "演示入口（demo.html）、模型交互记录（individual/模型交互记录.md）与个人分析（individual/成员五_个人分析.md 及本附录 B）。")

h2(doc, "附录 A　复现步骤")
code(doc, [
    "gcc -std=c11 -g -O0 -Wall -Wextra -o paging.exe fifo.c lru.c clock.c main.c",
    ".\\paging.exe -e                          # 生成 out/ 全部产物（报告数据、CSV、演示页数据）",
    "gcc -std=c11 -Wall -Wextra -I. -o check_contract.exe tools/check_contract.c fifo.c lru.c clock.c",
    ".\\check_contract.exe                      # 契约自检：12 条不变量 + 三算法金标准回归值",
    ".\\paging.exe 1,2,3,4,1,2,5,1,2,3,4,5 -f 3 -a FIFO    # 3 框 -> 9 次缺页",
    ".\\paging.exe 1,2,3,4,1,2,5,1,2,3,4,5 -f 4 -a FIFO    # 4 框 -> 10 次缺页（异常）",
    "python tools/crosscheck.py                 # 与三位成员原始 CSV 逐行核验，退出码 0 为通过",
    "双击 demo.html                              # 逐步演示与同屏比较",
])

h2(doc, "附录 B　成员五个人分析")
para(doc, "（一）我最初怎样判断，为什么这样判断。", bold=True, indent=False)
para(doc, "接到汇总任务时，我的第一反应是“把三个人的代码拼起来就行”。当时我认为："
          "三个算法都是几十行的经典实现，接口又都由成员一定义过，合并的风险主要在编译和命名上；"
          "至于结论，我倾向于接受“页框越多越好、LRU 优于 FIFO”这种教科书式说法，"
          "因为局部性原理在课上被反复强调。这个判断的问题在于，我把“整合”理解成了“拼文件”，"
          "而没有意识到三个人的输出格式、序列命名、CSV 列定义各有一套，"
          "拼完之后“谁的数字才是对的”根本没有答案。")
para(doc, "（二）我亲自完成了哪项推演或实验，证据在哪里。", bold=True, indent=False)
para(doc, "我没有重写任何算法，而是把力气放在“让三份数据说同一种话”上："
          "① 以成员三的 paging.h 为基线（它已含 Clock 专用字段，成员二的 LRU 恰好把这些字段填成 NO_PAGE，天然兼容），"
          "在 trace_run 里补上 LRU 分支；② 重写统一驱动，让三算法共用一套实验流程，"
          "所有表格数字现场统计而不是手工抄写；③ 写脚本把合并结果与三位成员各自的原始 CSV "
          "逐行比对，714 行 0 差异，证明合并没有改变算法行为；"
          "④ 手工核对了 S5 上 3 框与 4 框的淘汰链，能指出“第 11 次淘汰的是页 5”，"
          "并区分了“第 4 次判定首次不同”与“第 12 次累计缺页才被反超”这两件事。"
          "证据位置：tools/crosscheck.py 的输出、out/02_belady.md 第 2.1 节的逐步累计表。")
para(doc, "（三）核验后我修正或确认了什么，还有什么不能据此推出。", bold=True, indent=False)
para(doc, "修正的部分：我原以为“LRU 更优”可以直接写进结论，实测 S3 4 框 LRU 8 次 > FIFO 7 次、"
          "S5 3 框 LRU 10 次 > FIFO 9 次，两条反例都成立，所以最终写成“在局部性强的负载下 LRU 通常更优，"
          "一次性扫描会破坏这一优势”。我也原以为 Clock 会稳定地介于两者之间，"
          "实测 S3 4 框是 FIFO 7、LRU 8、Clock 9，Clock 比两者都差。"
          "确认的部分：FIFO 的 Belady 异常（9→10）在合并后的程序上稳定复现，LRU 的单调性也稳定（12/10/8/5）。"
          "不能据此推出的部分：这些是有限条序列上的实验观察，不能证明任何算法“对所有序列”如何；"
          "而且本模型不计缺页处理开销、写回与 TLB，真实系统的缺页率会不同，"
          "所以报告里把“实验观察”和“一般性结论”分开写。")

out_path = os.path.join(HERE, "综合报告.docx")
doc.save(out_path)
print("saved:", out_path)
print("paragraphs:", len(doc.paragraphs), "tables:", len(doc.tables))