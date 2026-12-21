"""Generate the two electrical review sheets and pin list. Run with --check to verify."""
import argparse
import csv
import io
from collections import Counter
from html import escape
from pathlib import Path
import xml.etree.ElementTree as ET

DOCS = Path(__file__).resolve().parents[1] / "docs"
NAME = "79D隔离烧录板"
U, UG, T, TG = "USB_3V3", "USB_GND", "3V3_T", "GND_CTL"
chips, parts = {}, {}
# Signal names start with U_ or T_ to make a cross-domain connection detectable.
# Each row is (pin group, label, net). NC pins are individually open.
def chip(ref, model, rows):
    chips[ref] = (model, rows)


def part(ref, value, a, b):
    assert ref not in parts
    parts[ref] = (value, a, b)


chip("J1", "TYPE-C-31-M-12", [
    ("A4 A9 B4 B9", "VBUS", "U_VBUS"), ("A1 A12 B1 B12", "GND", UG),
    ("SH", "SHELL ×4", UG), ("A5", "CC1", "U_CC1"), ("B5", "CC2", "U_CC2"),
    ("A6 B6", "D+", "U_DP"), ("A7 B7", "D−", "U_DM"), ("A8 B8", "SBU", "NC")])
chip("D1", "USBLC6-2SC6", [
    ("1 6", "I/O1", "U_DM"), ("3 4", "I/O2", "U_DP"),
    ("5", "VBUS", "U_VBUS"), ("2", "GND", UG)])
chip("U1", "TPS62162DSGT", [
    ("2 3", "VIN / EN", "U_5V"), ("7", "SW", "U_SW"), ("6", "VOS", U),
    ("8", "PG", "U_PG"), ("1 4", "PGND / AGND", UG), ("5 9", "FB / EP", UG)])
part("R1", "5.1 kΩ", "U_CC1", UG)
part("R2", "5.1 kΩ", "U_CC2", UG)
part("R3", "0 Ω", "U_DP", "U_FT_DP")
part("R4", "0 Ω", "U_DM", "U_FT_DM")
part("F1", "PTC 0.5 A", "U_VBUS", "U_5V")
part("L1", "2.2 µH", "U_SW", U)
part("R5", "100 kΩ", "U_PG", U)
part("C1", "10 µF", "U_5V", UG)
part("C2", "22 µF", U, UG)
part("C3", "100 nF", U, UG)

chip("U6", "FT2232HQ · QFN64 + EP", [
    ("8", "USBDP", "U_FT_DP"), ("7", "USBDM", "U_FT_DM"),
    ("2", "OSCI", "U_XI"), ("3", "OSCO", "U_XO"),
    ("6", "REF", "U_REF"), ("14", "RESET#", "U_RST_N"),
    ("63", "EECS", "U_CS"), ("62", "EECLK", "U_CLK"), ("61", "EEDATA", "U_EE"),
    ("16", "ADBUS0 · TCK", "U_TCK"), ("17", "ADBUS1 · TDI", "U_TDI"),
    ("18", "ADBUS2 · TDO", "U_TDO"), ("19", "ADBUS3 · TMS", "U_TMS"),
    ("21", "ADBUS4 · TRSTn", "U_TRST_N"), ("32", "ACBUS5 · DET", "U_DET"),
    ("38", "BDBUS0 · TXD", "U_TXD"), ("39", "BDBUS1 · RXD", "U_RXD"),
    ("40 41", "RTS# / CTS#", "U_LOOP"),
    ("20 31 42 56", "VCCIO", U), ("50", "VREGIN", U),
    ("49", "VREGOUT", "U_1V8"), ("12 37 64", "VCORE", "U_1V8"),
    ("4", "VPHY", "U_PHY"), ("9", "VPLL", "U_PLL"),
    ("13", "TEST", UG), ("10 65", "AGND / EP", UG),
    ("1 5 11 15", "GND", UG), ("25 35 47 51", "GND", UG),
    ("22 23 24", "ADBUS5–7", "NC"), ("26 27 28 29 30", "ACBUS0–4", "NC"),
    ("33 34", "ACBUS6–7", "NC"), ("43 44 45 46", "BDBUS4–7", "NC"),
    ("48 52 53 54", "BCBUS0–3", "NC"), ("55 57 58 59", "BCBUS4–7", "NC"),
    ("36 60", "SUSPEND# / PWREN#", "NC")])
chip("U8", "93LC56BT-I/OT · ×16", [
    ("6", "VCC", U), ("2", "VSS", UG), ("5", "CS", "U_CS"),
    ("4", "CLK", "U_CLK"), ("3", "DI", "U_EE"), ("1", "DO", "U_DO")])
chip("Y1", "12 MHz · CL 20 pF", [
    ("1", "X1", "U_XI"), ("3", "X2", "U_XO"), ("2 4", "CASE", UG)])
part("R6", "12 kΩ 1%", "U_REF", UG)
part("R7", "1 kΩ", "U_RST_N", U)
part("R8", "1 kΩ", "U_DET", UG)
part("R9", "2.2 kΩ", "U_DO", "U_EE")
part("R10", "10 kΩ", "U_DO", U)
part("R11", "4.7 kΩ", "U_TRST_N", UG)
part("R12", "4.7 kΩ", "U_TXD", U)
part("C4", "100 nF", U, UG)
part("C5", "36 pF", "U_XI", UG)
part("C6", "36 pF", "U_XO", UG)
for n in range(7, 12):
    part(f"C{n}", "100 nF", U, UG)
part("C12", "3.3 µF", "U_1V8", UG)
for n in range(13, 16):
    part(f"C{n}", "100 nF", "U_1V8", UG)
for i, net in enumerate(("U_PHY", "U_PLL")):
    part(f"FB{i+1}", "600 Ω @100 MHz", U, net)
    part(f"C{16+2*i}", "4.7 µF", net, UG)
    part(f"C{17+2*i}", "100 nF", net, UG)

# Cable number, FT pin, USB net, isolator and its USB and target pins,
# series resistor, cable net, PTP pin, MCU function. TX/RX named at MCU.
paths = [
    (1, 16, "U_TCK", "U5", 3, 14, "R13", "T_TCK", 81, "TCK"),
    (5, 17, "U_TDI", "U5", 4, 13, "R14", "T_TDI", 77, "TDI"),
    (3, 19, "U_TMS", "U5", 5, 12, "R15", "T_TMS", 80, "TMS"),
    (11, 38, "U_TXD", "U5", 6, 11, "R16", "T_MCU_RX", 131, "GPIO43 · RX"),
    (7, 18, "U_TDO", "U7", 14, 3, "RM1", "T_TDO", 78, "TDO"),
    (13, 39, "U_RXD", "U7", 13, 4, "RM2", "T_MCU_TX", 130, "GPIO42 · TX"),
    (9, 21, "U_TRST_N", "U7", 12, 5, "R17", "T_TRST_N", 79, "TRSTn")]
chip("U5", "ISO7240CDWR", [
    ("1", "VCC1", U), ("2 8", "GND1", UG), ("7", "NC", "NC"),
    ("16 10", "VCC2 / EN", T), ("9 15", "GND2", TG)])
chip("U7", "ISO6731FDWR", [
    ("16 10", "VCC2 / EN2", U), ("9 15", "GND2", UG),
    ("1 7", "VCC1 / EN1", T), ("2 8", "GND1", TG), ("6 11", "NC", "NC")])
chip("MCU", "F28379DPTP · 仅本接口", [])
for ref in ("J2", "JM1"):
    chip(ref, "IDC 2×8 · 2.54 mm", [("2 4 6 8 10 12 14 16", "GND", TG), ("15", "VCC", T)])
for i, (j, ft, un, ic, u, t, r, net, ptp, func) in enumerate(paths):
    rev = j in (7, 13)
    ch = ("ABCD" if ic == "U5" else "ABC")[i if i < 4 else i-4]
    driver, receiver = net + "_S", net
    if j == 9:
        receiver = "T_TRST_M"
    chips[ic][1].extend([(str(u), ("OUT" if rev else "IN")+ch, un),
                         (str(t), ("IN" if rev else "OUT")+ch, net if rev else driver)])
    for ref in ("J2", "JM1"):
        chips[ref][1].append((str(j), func, net))
    chips["MCU"][1].append((str(ptp), func, driver if rev else receiver))
    part(r, "33 Ω", driver, net)
part("SM1", "RUN 开 / DEBUG 合", "T_TRST_N", "T_TRST_M")
part("RM3", "2.2 kΩ", "T_TRST_M", TG)
part("RM4", "10 kΩ", "T_MCU_RX", T)
part("R18", "10 kΩ", "T_MCU_TX", T)
part("R19", "10 kΩ", "T_TDO", T)
for n in range(20, 26):
    part(f"C{n}", "100 nF" if n < 24 else "1 µF", *[(U, UG), (T, TG)][n % 2])

def rows():
    for ref, (model, groups) in chips.items():
        for pins, label, net in groups:
            for pin in pins.split():
                yield ref, model, pin, label, net
    for ref, (value, a, b) in parts.items():
        for n, net in enumerate((a, b), 1):
            yield ref, value, str(n), "端子", net


def validate():
    pin = {(r, p): n for r, _, p, _, n in rows()}
    assert len(pin) == len(list(rows()))
    for ref, n in dict(U1=9, D1=6, U6=65, U8=6, Y1=4, U5=16, U7=16, J2=16, JM1=16).items():
        assert {int(p) for r, p in pin if r == ref} == set(range(1, n+1)), ref
    counts = Counter(pin.values())
    assert all(v >= 2 for k, v in counts.items() if k != "NC")
    for (ref, p), net in pin.items():
        if net == "NC":
            continue
        usb = ref in ("J1", "D1", "U1", "U6", "U8", "Y1")
        if ref in ("U5", "U7"):
            usb = (int(p) <= 8) == (ref == "U5")
        if ref in parts:
            usb = (ref in ("F1", "L1", "FB1", "FB2") or
                   (ref.startswith("R") and not ref.startswith("RM") and int(ref[1:]) <= 12) or
                   (ref.startswith("C") and int(ref[1:]) in (*range(1, 21), 22, 24)))
        assert net.startswith(("U_", "USB_") if usb else ("T_", T, TG)), (ref, p, net)
    assert chips["U7"][0] == "ISO6731FDWR"
    assert parts["RM3"] == ("2.2 kΩ", "T_TRST_M", TG)
    assert parts["SM1"][1:] == ("T_TRST_N", "T_TRST_M")
    for j, ft, un, ic, u, t, r, net, ptp, _ in paths:
        assert pin["U6", str(ft)] == pin[ic, str(u)] == un
        assert pin["JM1", str(j)] == pin["J2", str(j)] == pin[r, "2"] == net
        src, end = pin[ic, str(t)], pin["MCU", str(ptp)]
        if j in (7, 13):
            src, end = end, src
        assert src == pin[r, "1"] and end == ("T_TRST_M" if j == 9 else net)
    for ref in ("JM1", "J2"):
        assert all(pin[ref, str(n)] == TG for n in range(2, 17, 2))
        assert pin[ref, "15"] == T
    assert sorted((p[0], p[1], p[8]) for p in paths) == [
        (1, 16, 81), (3, 19, 80), (5, 17, 77), (7, 18, 78),
        (9, 21, 79), (11, 38, 131), (13, 39, 130)]


INK, BLUE, GREEN, GOLD = "#142c46", "#1b558a", "#006757", "#9c420f"
FAINT, WHITE = "#c4d4df", "#ffffff"
W = 2000


def color(net):
    return GREEN if net.startswith(("T_", T, TG)) else BLUE


class Sheet:
    def __init__(self, index, title, sub, h):
        self.svg = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{h}" '
                    f'viewBox="0 0 {W} {h}" font-family="Microsoft YaHei, Noto Sans CJK SC, sans-serif">',
                    f'<title>{escape(title)}</title>']
        self.box(0, 0, W, h, "#f2f6f8")
        self.box(0, 0, W, 126, INK)
        self.text(48, 56, title, 35, WHITE, bold=True)
        self.text(48, 100, sub, 21, "#c8deed")
        self.text(1950, 60, f"27DS    /    DBG–79D      •      0{index}  /  02", 22, WHITE, "end", True)
        self.text(1950, 99, "电气评审稿     ·     非生产图", 19, "#fcd59c", "end")
        self.used = set()

    def box(self, x, y, w, h, fill=WHITE, stroke="none", radius=0):
        self.svg.append(f'<rect x="{x}" y="{y}" width="{w}" height="{h}" rx="{radius}" '
                        f'fill="{fill}" stroke="{stroke}" stroke-width="2"/>')

    def text(self, x, y, s, size=20, c=INK, align="start", bold=False):
        self.svg.append(f'<text x="{x}" y="{y}" font-size="{size}" text-anchor="{align}" '
                        f'font-weight="{700 if bold else 400}" fill="{c}">{escape(str(s))}</text>')

    def wire(self, x, y, x2, y2, c=BLUE, width=2.5):
        self.svg.append(f'<path d="M{x} {y} L{x2} {y2}" stroke="{c}" stroke-width="{width}"/>')

    def panel(self, x, y, w, h, title, c=BLUE):
        self.box(x, y, w, h, WHITE, FAINT, 12)
        self.text(x+24, y+40, title, 25, c, bold=True)
        self.wire(x+23, y+58, x+w-23, y+58, FAINT, 1.5)

    def device(self, x, y, ref, pitch=31):
        model, groups = chips[ref]
        self.box(x, y, 360, 56+pitch*len(groups), "#eef5fb", "#94b2ce", 4)
        self.text(x+16, y+34, f"{ref}    {model}", 22, BLUE, bold=True)
        for k, (pins, label, net) in enumerate(groups):
            v = y+58+k*pitch
            self.text(x+16, v+7, label, 17 if len(label) > 16 else 19)
            self.text(x+346, v+7, pins.replace(" ", ","), 17, BLUE, "end")
            self.wire(x+360, v, x+411, v)
            if net == "NC":
                self.wire(x+405, v-6, x+417, v+6, GOLD)
                self.wire(x+405, v+6, x+417, v-6, GOLD)
            self.text(x+425, v+7, net, 19, BLUE if net != "NC" else GOLD, bold=True)
        return y+56+pitch*len(groups)+16

    def symbol(self, ref, x, y, c):
        self.used.add(ref)
        if ref.startswith("C"):
            for i in (-5, 5):
                self.wire(x+i, y-12, x+i, y+12, c, 3)
            for i in (-1, 1):
                self.wire(x+23*i, y, x+5*i, y, c)
        elif ref == "L1":
            self.svg.append(f'<path d="M{x-23} {y}'+(' a5.75 7 0 0 1 11.5 0'*4)+
                            f'" fill="none" stroke="{c}" stroke-width="2.5"/>')
        elif ref == "SM1":
            self.wire(x-23, y, x+19, y-15, c)
            for i in (-23, 23):
                self.svg.append(f'<circle cx="{x+i}" cy="{y}" r="4" fill="{c}"/>')
        else:
            self.box(x-23, y-7, 46, 14, WHITE, c)

    def branches(self, x, y, refs, pitch=40):
        for ref in refs:
            value, a, b = parts[ref]
            c = color(a)
            self.text(x, y+7, ref, 19, c, bold=True)
            self.text(x+64, y+7, value, 17)
            self.text(x+337, y+7, a, 18, c, "end")
            self.wire(x+348, y, x+375, y, c)
            self.symbol(ref, x+398, y, c)
            self.wire(x+421, y, x+448, y, c)
            self.text(x+459, y+7, b, 18, c)
            y += pitch
        return y

    def finish(self):
        xml = "\n".join(self.svg+["</svg>", ""])
        ET.fromstring(xml)
        return xml


def seq(letter, start, end):
    return [f"{letter}{n}" for n in range(start, end+1)]


def page_one():
    s = Sheet(1, "XDS100v2    /    USB 电源与双通道调试核心",
              "同名网络相连    ·    成组脚号逐一接至所示网络    ·    NC 各自悬空    ·    本页所有电源和地均在电脑侧", 1650)
    for x, title in [(36, "01    USB-C 设备口与 3.3 V 电源"),
                     (687, "02    FTDI   /   A 口 JTAG   +   B 口 UART"),
                     (1338, "03    配置、晶振与去耦")]:
        s.panel(x, 152, 626, 1418, title)
    y = s.device(60, 235, "J1")
    y = s.device(60, y, "D1")
    y = s.device(60, y, "U1")
    s.branches(60, y+15, seq("R", 1, 4)+["F1", "L1", "R5", "C1", "C2", "C3"], 45)
    s.text(60, 1527, "F1 为自恢复保险丝。VBUS 浪涌须带载验证。", 19, GOLD)
    y = s.device(711, 235, "U6", 30)
    s.branches(711, y+12, ["R6", "R7", "R8", "R11", "R12"], 36)
    s.text(711, 1550, "U6 的 7 路调试信号接第 2 页。RTS# 与 CTS# 仅本地互连。", 18, BLUE)
    y = s.device(1362, 235, "U8")
    y = s.device(1362, y, "Y1")
    s.branches(1362, y+12, ["R9", "R10"]+seq("C", 4, 15)+["FB1", "C16", "C17", "FB2", "C18", "C19"], 39)
    for i, txt in enumerate(("C4 配 U8。C7～C11 依次接 U6 的 20、31、42、56、50 脚。",
                             "C12 配 U6.49。C13～C15 配 U6 的 12、37、64 脚。",
                             "FB1、FB2 额定电流 ≥ 300 mA。Y1 为 FTDI 专用无源晶体。")):
        s.text(1362, 1471+i*33, txt, 18, BLUE)
    s.text(40, 1620, "配置参考    /    TI F28379D_LAUNCHXL.xml       •       A 口 D2XX，B 口 VCP       •       主控 20 MHz 有源振荡器独立于 Y1", 21, INK, bold=True)
    return s

def page_two():
    s = Sheet(2, "隔离 JTAG 与 SCI-A    /    单根 16 芯直通排线",
              "蓝色为 USB 域    ·    绿色为主控域    ·    通道按隔离器脚位排列    ·    箭头表示数据流向    ·    排线信号以主控收发命名", 1490)
    s.box(36, 150, 1928, 790, WHITE, FAINT, 12)
    for x, label, c in [(67, "第 1 页  /  U6", BLUE), (433, "数字隔离", BLUE),
                        (760, "烧录板目标侧", GREEN), (1094, "J2", GREEN),
                        (1185, "1 ∶ 1 直通", GREEN), (1355, "JM1", GREEN),
                        (1480, "主控板", GREEN), (1705, "79D  /  PTP", GREEN)]:
        s.text(x, 199, label, 23, c, bold=True)
    s.wire(60, 220, 1940, 220, FAINT)
    for ic, y, h in [("U5", 246, 320), ("U7", 588, 255)]:
        s.box(395, y, 315, h, "#edf4fa", FAINT, 6)
        s.box(557, y+49, 152, h-50, "#e5f5ef")
        s.text(552, y+32, ic+"    "+chips[ic][0], 21, INK, "middle", True)
        for x in (546, 557):
            s.wire(x, y+49, x, y+h-5, GOLD, 3)
    for x in (1110, 1377):
        s.box(x-33, 244, 66, 674, "#e5f5ef", FAINT, 6)
    for i, (j, ft, un, ic, u, t, r, net, ptp, func) in enumerate(paths):
        y = (320+70*i) if i < 4 else (665+70*(i-4))
        rev = j in (7, 13)
        ch = "ABCDABC"[i]
        s.text(68, y+7, f"U6.{ft}", 21, BLUE, bold=True)
        s.wire(158, y, 395, y)
        s.text(264, y-10, un, 19, BLUE, "middle")
        s.text(416, y+7, f"{u}  "+("OUT" if rev else "IN")+ch, 19, BLUE, bold=True)
        s.text(691, y+7, ("IN" if rev else "OUT")+ch+f"  {t}", 19, GREEN, "end", True)
        s.text(551, y+9, "◀" if rev else "▶", 25, INK, "middle")
        s.wire(710, y, 1077, y, GREEN)
        s.wire(1143, y, 1344, y, GREEN)
        s.wire(1410, y, 1665, y, GREEN)
        s.text(1243, y+7, "◀" if rev else "▶", 21, GREEN, "middle")
        for x in (1110, 1377):
            s.text(x, y+8, j, 23, GREEN, "middle", True)
        s.text(975, y-10, net, 18, GREEN, "middle")
        x = 1535 if rev else 808
        s.symbol(r, x, y, GREEN)
        s.text(x, y-17, f"{r}  33 Ω", 17, GREEN, "middle", True)
        if j == 9:
            s.box(1512, y-4, 46, 8)
            s.symbol("SM1", 1535, y, GREEN)
            s.text(1535, y-23, "SM1   RUN", 18, GREEN, "middle", True)
            s.text(1610, y+28, "T_TRST_M", 17, GREEN, "middle")
        s.text(1684, y+7, f"{ptp}   {func}", 22, GREEN, bold=True)
    s.text(68, 894, "主控独立供电    /    USB 与目标侧无电源、地或信号直连", 23, GOLD, bold=True)
    s.text(1056, 893, "3V3_T", 20, GREEN, "end", True)
    for x in (1110, 1377):
        s.text(x, 895, "15", 23, GREEN, "middle", True)
    s.wire(1143, 886, 1344, 886, GREEN)
    s.text(1243, 893, "◀", 21, GREEN, "middle")
    s.text(1430, 894, "主控 3.3 V 供隔离器目标侧使用", 21, GREEN, bold=True)
    for x, title in [(36, "01    U5  /  四路前向，失电默认高"),
                     (687, "02    U7  /  两回一发，F 版默认低"),
                     (1338, "03    偏置与启动选择")]:
        s.panel(x, 965, 626, 407, title, GREEN)
    for x, ic, caps in [(60, "U5", ["C20", "C21", "C24"]), (711, "U7", ["C22", "C23", "C25"])]:
        for i, (pins, label, net) in enumerate(chips[ic][1][:5]):
            c = color(net) if net != "NC" else GOLD
            y = 1060+36*i
            s.text(x, y, ic+"."+pins.replace(" ", ", "), 19, c, bold=True)
            s.text(x+156, y, label, 18, c)
            s.wire(x+345, y-7, x+429, y-7, c)
            s.text(x+446, y, net, 19, c, bold=True)
        s.branches(x, 1250, caps, 40)
    s.branches(1362, 1060, ["R18", "R19", "RM3", "RM4"], 44)
    for i, txt in enumerate(("SM1 断开为 RUN，闭合为 DEBUG。RM3 留在 MCU 侧。",
                             "R18、R19 在烧录板。RM、SM、JM 位号在主控板。",
                             "XRSn 独立复位，启动选择 GPIO72 / 84 留在主控板。",
                             "源端串阻均为初值，须用实测波形复核。")):
        s.text(1362, 1238+i*34, txt, 19, INK)
    s.text(44, 1424, "J2 与 JM1     /     2×8 P 转 2×8 P，2.54 mm，带防反键。两端的 2、4、6、8、10、12、14、16 全接 GND_CTL。", 22, GREEN, bold=True)
    s.text(44, 1463, "本接口为自定义线序，图中行序不是座子视图。禁止插接 TI 14 针、HMI、普通 ARM 调试口或带电插拔排线。", 21, GOLD)
    return s


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="verify tracked sheets without writing")
    args = parser.parse_args()
    if not __debug__:
        parser.error("Run without -O so that checks are enabled")
    validate()
    out = io.StringIO()
    writer = csv.writer(out, lineterminator="\n")
    writer.writerow(["所在板", "位号", "型号或初值", "脚号或触点", "功能", "网络"])
    for ref, *row in rows():
        side = "主控板" if ref.startswith(("JM", "RM", "SM", "MCU")) else "烧录板"
        writer.writerow([side, ref, *row])
    a, b = page_one(), page_two()
    assert (a.used | b.used) == set(parts) and not (a.used & b.used)
    files = {"_1_USB.svg": a.finish(), "_2_隔离.svg": b.finish(), "_逐脚连接.csv": out.getvalue()}
    for suffix, data in files.items():
        f = DOCS / (NAME + suffix)
        if args.check:
            if f.read_text(encoding="utf-8-sig") != data:
                raise SystemExit(f"Out of date: {f}")
        else:
            f.write_text(data, encoding="utf-8-sig" if suffix.endswith(".csv") else "utf-8", newline="\n")
    print(f"PASS: {len(list(rows()))} terminal rows, 7 signal paths, IDC16, two domains, {len(files)} files")


if __name__ == "__main__":
    main()
