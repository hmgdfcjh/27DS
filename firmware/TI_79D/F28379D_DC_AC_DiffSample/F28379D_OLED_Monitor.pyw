# -*- coding: utf-8 -*-
"""
F28379D_OLED_Monitor.pyw
LAUNCHXL-F28379D 交直流双板 16-bit 差分采样上位机
- 1:1 像素级同步镜像单片机 128x64 SSD1306 OLED 五页显示内容
- 同屏实时仪表盘 (DC/AC 电压电流功率频率、16-bit 原始差分值、8 脚单端对地电压、4 路按键)
- 内置 10 kSPS 工频波形示波器 (串口命令 W)
"""

import queue
import re
import threading
import time
import tkinter as tk
from tkinter import messagebox, ttk

import serial
import serial.tools.list_ports

# ---------------- 与单片机 oled_ssd1306.c 完全一致的 5x7 ASCII 点阵字库 ----------------
FONT5X7 = [
    (0x00,0x00,0x00,0x00,0x00),(0x00,0x00,0x5F,0x00,0x00),(0x00,0x07,0x00,0x07,0x00),(0x14,0x7F,0x14,0x7F,0x14),
    (0x24,0x2A,0x7F,0x2A,0x12),(0x23,0x13,0x08,0x64,0x62),(0x36,0x49,0x55,0x22,0x50),(0x00,0x05,0x03,0x00,0x00),
    (0x00,0x1C,0x22,0x41,0x00),(0x00,0x41,0x22,0x1C,0x00),(0x08,0x2A,0x1C,0x2A,0x08),(0x08,0x08,0x3E,0x08,0x08),
    (0x00,0x50,0x30,0x00,0x00),(0x08,0x08,0x08,0x08,0x08),(0x00,0x60,0x60,0x00,0x00),(0x20,0x10,0x08,0x04,0x02),
    (0x3E,0x51,0x49,0x45,0x3E),(0x00,0x42,0x7F,0x40,0x00),(0x42,0x61,0x51,0x49,0x46),(0x21,0x41,0x45,0x4B,0x31),
    (0x18,0x14,0x12,0x7F,0x10),(0x27,0x45,0x45,0x45,0x39),(0x3C,0x4A,0x49,0x49,0x30),(0x01,0x71,0x09,0x05,0x03),
    (0x36,0x49,0x49,0x49,0x36),(0x06,0x49,0x49,0x29,0x1E),(0x00,0x36,0x36,0x00,0x00),(0x00,0x56,0x36,0x00,0x00),
    (0x00,0x08,0x14,0x22,0x41),(0x14,0x14,0x14,0x14,0x14),(0x41,0x22,0x14,0x08,0x00),(0x02,0x01,0x51,0x09,0x06),
    (0x32,0x49,0x79,0x41,0x3E),(0x7E,0x11,0x11,0x11,0x7E),(0x7F,0x49,0x49,0x49,0x36),(0x3E,0x41,0x41,0x41,0x22),
    (0x7F,0x41,0x41,0x22,0x1C),(0x7F,0x49,0x49,0x49,0x41),(0x7F,0x09,0x09,0x01,0x01),(0x3E,0x41,0x41,0x51,0x32),
    (0x7F,0x08,0x08,0x08,0x7F),(0x00,0x41,0x7F,0x41,0x00),(0x20,0x40,0x41,0x3F,0x01),(0x7F,0x08,0x14,0x22,0x41),
    (0x7F,0x40,0x40,0x40,0x40),(0x7F,0x02,0x04,0x02,0x7F),(0x7F,0x04,0x08,0x10,0x7F),(0x3E,0x41,0x41,0x41,0x3E),
    (0x7F,0x09,0x09,0x09,0x06),(0x3E,0x41,0x51,0x21,0x5E),(0x7F,0x09,0x19,0x29,0x46),(0x46,0x49,0x49,0x49,0x31),
    (0x01,0x01,0x7F,0x01,0x01),(0x3F,0x40,0x40,0x40,0x3F),(0x1F,0x20,0x40,0x20,0x1F),(0x7F,0x20,0x18,0x20,0x7F),
    (0x63,0x14,0x08,0x14,0x63),(0x03,0x04,0x78,0x04,0x03),(0x61,0x51,0x49,0x45,0x43),(0x00,0x00,0x7F,0x41,0x41),
    (0x02,0x04,0x08,0x10,0x20),(0x41,0x41,0x7F,0x00,0x00),(0x04,0x02,0x01,0x02,0x04),(0x40,0x40,0x40,0x40,0x40),
    (0x00,0x01,0x02,0x04,0x00),(0x20,0x54,0x54,0x54,0x78),(0x7F,0x48,0x44,0x44,0x38),(0x38,0x44,0x44,0x44,0x20),
    (0x38,0x44,0x44,0x48,0x7F),(0x38,0x54,0x54,0x54,0x18),(0x08,0x7E,0x09,0x01,0x02),(0x08,0x14,0x54,0x54,0x3C),
    (0x7F,0x08,0x04,0x04,0x78),(0x00,0x44,0x7D,0x40,0x00),(0x20,0x40,0x44,0x3D,0x00),(0x00,0x7F,0x10,0x28,0x44),
    (0x00,0x41,0x7F,0x40,0x00),(0x7C,0x04,0x18,0x04,0x78),(0x7C,0x08,0x04,0x04,0x78),(0x38,0x44,0x44,0x44,0x38),
    (0x7C,0x14,0x14,0x14,0x08),(0x08,0x14,0x14,0x18,0x7C),(0x7C,0x08,0x04,0x04,0x08),(0x48,0x54,0x54,0x54,0x20),
    (0x04,0x3F,0x44,0x40,0x20),(0x3C,0x40,0x40,0x20,0x7C),(0x1C,0x20,0x40,0x20,0x1C),(0x3C,0x40,0x30,0x40,0x3C),
    (0x44,0x28,0x10,0x28,0x44),(0x0C,0x50,0x50,0x50,0x3C),(0x44,0x64,0x54,0x4C,0x44),(0x00,0x08,0x36,0x41,0x00),
    (0x00,0x00,0x7F,0x00,0x00),(0x00,0x41,0x36,0x08,0x00),(0x08,0x08,0x2A,0x1C,0x08),(0x00,0x00,0x00,0x00,0x00),
]

OLED_W, OLED_H = 128, 64
OLED_SCALE = 3  # 384 x 192 px


class VirtualOLED:
    """1:1 像素级模拟 F28379D 固件的 SSD1306 128x64 显存并输出 PhotoImage"""

    def __init__(self, fg="#4CE8FF", bg="#060A12"):
        self.fg = fg
        self.bg = bg
        self.buf = [[0] * OLED_W for _ in range(OLED_H)]

    def clear(self):
        for y in range(OLED_H):
            row = self.buf[y]
            for x in range(OLED_W):
                row[x] = 0

    def pset(self, x, y, on=1):
        if 0 <= x < OLED_W and 0 <= y < OLED_H:
            self.buf[y][x] = 1 if on else 0

    def hline(self, x0, x1, y, on=1):
        if 0 <= y < OLED_H:
            for x in range(max(0, x0), min(OLED_W - 1, x1) + 1):
                self.buf[y][x] = 1 if on else 0

    def fill(self, x0, y0, x1, y1, on=1):
        for y in range(max(0, y0), min(OLED_H - 1, y1) + 1):
            self.hline(x0, x1, y, on)

    def char(self, x, y, c, inv=0):
        idx = ord(c) - 32 if 32 <= ord(c) <= 127 else 0
        glyph = FONT5X7[idx]
        for col in range(5):
            bits = glyph[col]
            for row in range(7):
                on = 1 if ((bits >> row) & 1) else 0
                self.pset(x + col, y + row, (not on) if inv else on)
        if inv:
            for row in range(7):
                self.pset(x + 5, y + row, 1)

    def text(self, x, y, s, inv=0):
        for ch in s:
            self.char(x, y, ch, inv)
            x += 6

    def text2x(self, x, y, s):
        for ch in s:
            idx = ord(ch) - 32 if 32 <= ord(ch) <= 127 else 0
            glyph = FONT5X7[idx]
            for col in range(5):
                bits = glyph[col]
                for row in range(7):
                    if (bits >> row) & 1:
                        px, py = x + col * 2, y + row * 2
                        self.pset(px, py, 1)
                        self.pset(px + 1, py, 1)
                        self.pset(px, py + 1, 1)
                        self.pset(px + 1, py + 1, 1)
            x += 12

    def render_page(self, page, state):
        self.clear()
        self.fill(0, 0, 127, 9, 1)
        ac_cal = state["ac_cal"]
        if page == 0:
            self.text(2, 1, "DC+AC DIFF METER 1/5", 1)
            self.text(2, 13, "DC V:", 0)
            self.text(36, 13, f"{state['dcv']:.3f}", 0)
            self.text(84, 13, "V", 0)
            self.text(2, 23, "DC I:", 0)
            self.text(36, 23, f"{state['dci']:.3f}", 0)
            self.text(84, 23, "A", 0)
            self.hline(0, 127, 33, 1)
            self.text(2, 37, "AC V:", 0)
            self.text(36, 37, f"{state['acv']:.2f}", 0)
            self.text(84, 37, "Vrms", 0)
            self.text(2, 47, "AC I:", 0)
            self.text(36, 47, f"{state['aci']:.3f}", 0)
            self.text(84, 47, "Arms", 0)
            self.text(2, 56, "F:", 0)
            self.text(16, 56, f"{state['freq']:.1f}", 0)
            self.text(50, 56, "Hz", 0)
            rly_txt = "[HOLD]" if state["hold"] else ("RLY:ON " if state["relay"] else "RLY:OFF")
            self.text(74, 56, rly_txt, 0)
        elif page == 1:
            self.text(2, 1, "DC CHANNEL [CAL] 2/5", 1)
            self.text(2, 16, "V:", 0)
            self.text2x(16, 13, f"{state['dcv']:.3f}")
            self.text(116, 20, "V", 0)
            self.hline(0, 127, 30, 1)
            self.text(2, 36, "I:", 0)
            self.text2x(16, 33, f"{state['dci']:.3f}")
            self.text(116, 40, "A", 0)
            self.hline(0, 127, 51, 1)
            self.text(2, 55, "P:", 0)
            self.text(16, 55, f"{state['dcv'] * state['dci']:.2f}", 0)
            self.text(64, 55, "W", 0)
            self.text(86, 55, "[HOLD]" if state["hold"] else "DC16b", 0)
        elif page == 2:
            self.text(2, 1, "AC CHANNEL [CAL] 3/5" if ac_cal else "AC CHANNEL [RAW] 3/5", 1)
            self.text(2, 16, "V:", 0)
            self.text2x(16, 13, f"{state['acv']:.2f}")
            self.text(108, 20, "Vr", 0)
            self.hline(0, 127, 30, 1)
            self.text(2, 36, "I:", 0)
            self.text2x(16, 33, f"{state['aci']:.3f}")
            self.text(108, 40, "Ar", 0)
            self.hline(0, 127, 51, 1)
            self.text(2, 55, "F:", 0)
            self.text(16, 55, f"{state['freq']:.2f}", 0)
            self.text(56, 55, "Hz", 0)
            self.text(80, 55, "RLY:ON " if state["relay"] else "RLY:OFF", 0)
        elif page == 3:
            self.text(2, 1, "ADCD/A/B 16b RAW 4/5", 1)
            self.text(2, 13, "DCVd:", 0); self.text(34, 13, f"{state['dcvd']:+.2f}", 0); self.text(106, 13, "mV", 0)
            self.text(2, 23, "ACVr:", 0); self.text(34, 23, f"{state['acv_ac']:.2f}", 0); self.text(106, 23, "mV", 0)
            self.text(2, 33, "ACMn:", 0); self.text(34, 33, f"{state['acv_mean']:+.1f}", 0); self.text(106, 33, "mV", 0)
            self.text(2, 43, "Vpk+:", 0); self.text(34, 43, f"{state['acv_max']:+.1f}", 0); self.text(106, 43, "mV", 0)
            self.text(2, 53, "Vpk-:", 0); self.text(34, 53, f"{state['acv_min']:+.1f}", 0); self.text(106, 53, "mV", 0)
        else:
            self.text(2, 1, "8-PIN SE & KEYS  5/5", 1)
            se = state["se"]
            self.text(2, 13, "D0/1:", 0); self.text(34, 13, f"{se[0]:.0f}", 0); self.text(64, 13, "/", 0); self.text(72, 13, f"{se[1]:.0f}", 0)
            self.text(2, 23, "A2/3:", 0); self.text(34, 23, f"{se[4]:.0f}", 0); self.text(64, 23, "/", 0); self.text(72, 23, f"{se[5]:.0f}", 0)
            self.text(2, 33, "B2/3:", 0); self.text(34, 33, f"{se[6]:.0f}", 0); self.text(64, 33, "/", 0); self.text(72, 33, f"{se[7]:.0f}", 0)
            self.hline(0, 127, 43, 1)
            km = state["keys"]
            kstr = "".join("1" if (km & (1 << i)) else "0" for i in range(4))
            self.text(2, 47, "K1-4:", 0); self.text(36, 47, kstr, 0)
            self.text(70, 47, "OLED:", 0); self.text(102, 47, state["oled_addr"].replace("0x", ""), 0)

    def to_photo(self, photo: tk.PhotoImage):
        """将 128x64 位图写入 PhotoImage (1x 写入后由 zoom 缩放, 刷新极快)"""
        fg, bg = self.fg, self.bg
        rows = []
        for y in range(OLED_H):
            row = self.buf[y]
            rows.append("{" + " ".join(fg if px else bg for px in row) + "}")
        photo.put(" ".join(rows))


class MonitorApp:
    def __init__(self, root: tk.Tk):
        self.root = root
        self.root.title("LAUNCHXL-F28379D 交直流差分采样上位机 (OLED 实时同步)")
        self.root.geometry("1040x680")
        self.root.minsize(980, 640)
        self.root.configure(bg="#0F172A")

        self.ser = None
        self.rx_thread = None
        self.stop_evt = threading.Event()
        self.rx_queue = queue.Queue()

        self.state = {
            "dcv": 0.0, "dci": 0.0, "dcvd": 0.0, "dcvpp": 0,
            "acv": 0.0, "aci": 0.0, "acv_ac": 0.0, "acv_pos": 0.0,
            "acv_mean": 0.0, "acv_min": 0.0, "acv_max": 0.0, "aci_rms": 0.0,
            "freq": 0.0, "keys": 0x0F, "hold": False, "relay": False,
            "se": [0.0] * 8,
            "oled_addr": "0x7A", "oled_ok": False,
            "dc_cal": 1, "ac_cal": 1, "sysclk": "200MHz",
            "ac_div": "141.000", "ac_g": "0.984096",
        }
        self.page = 0
        self.pkt_count = 0
        self.pkt_times = []
        self.wave_capturing = False
        self.wave_buf = []
        self.wave_v = []
        self.wave_i = []
        self.auto_wave_var = tk.BooleanVar(value=False)
        self.safe_off_var = tk.BooleanVar(value=True)
        self.last_auto_wave = 0.0

        self.voled = VirtualOLED()
        self.oled_img_1x = tk.PhotoImage(width=OLED_W, height=OLED_H)
        self.oled_img_3x = None

        self._build_styles()
        self._build_ui()
        self._refresh_ports(auto_select=True)
        self._redraw_oled()
        self._redraw_scope()

        # 启动后自动尝试连接默认检测到的 XDS100 (COM18)
        self.root.after(250, self._auto_connect_on_start)
        self.root.after(50, self._poll_queue)
        self.root.protocol("WM_DELETE_WINDOW", self._on_close)

    def _build_styles(self):
        style = ttk.Style()
        try:
            style.theme_use("clam")
        except Exception:
            pass
        style.configure("TCombobox", fieldbackground="#1E293B", background="#334155",
                        foreground="#F8FAFC", arrowcolor="#94A3B8")

    def _make_card(self, parent, title, accent="#38BDF8"):
        outer = tk.Frame(parent, bg="#1E293B", highlightbackground="#334155", highlightthickness=1)
        hdr = tk.Frame(outer, bg="#162032", height=28)
        hdr.pack(fill="x")
        hdr.pack_propagate(False)
        tk.Frame(hdr, bg=accent, width=4).pack(side="left", fill="y")
        tk.Label(hdr, text=f"  {title}", bg="#162032", fg="#E2E8F0",
                 font=("Microsoft YaHei UI", 10, "bold")).pack(side="left", pady=2)
        body = tk.Frame(outer, bg="#1E293B", padx=12, pady=8)
        body.pack(fill="both", expand=True)
        return outer, body, hdr

    def _build_ui(self):
        # ---------------- 顶部工具栏 ----------------
        top = tk.Frame(self.root, bg="#111827", pady=8, padx=12)
        top.pack(fill="x")

        tk.Label(top, text="串口:", bg="#111827", fg="#CBD5E1",
                 font=("Microsoft YaHei UI", 10)).pack(side="left")
        self.port_var = tk.StringVar()
        self.port_cb = ttk.Combobox(top, textvariable=self.port_var, width=28, state="readonly")
        self.port_cb.pack(side="left", padx=(6, 6))

        tk.Button(top, text="刷新", command=lambda: self._refresh_ports(False),
                  bg="#334155", fg="#F8FAFC", relief="flat", padx=8, pady=3,
                  font=("Microsoft YaHei UI", 9)).pack(side="left", padx=2)

        self.btn_conn = tk.Button(top, text="连接串口", command=self._toggle_connect,
                                  bg="#0284C7", fg="#FFFFFF", relief="flat", padx=12, pady=3,
                                  font=("Microsoft YaHei UI", 9, "bold"))
        self.btn_conn.pack(side="left", padx=(6, 12))

        self.btn_sync_p = tk.Button(top, text="同步切页 (P)", command=self._cmd_next_page,
                                    bg="#2563EB", fg="#FFFFFF", relief="flat", padx=10, pady=3,
                                    font=("Microsoft YaHei UI", 9))
        self.btn_sync_p.pack(side="left", padx=3)

        tk.Button(top, text="读8脚SE (S)", command=lambda: self._send_cmd("S"),
                  bg="#334155", fg="#E2E8F0", relief="flat", padx=10, pady=3,
                  font=("Microsoft YaHei UI", 9)).pack(side="left", padx=3)

        tk.Button(top, text="抓取波形 (W)", command=self._cmd_wave,
                  bg="#0D9488", fg="#FFFFFF", relief="flat", padx=10, pady=3,
                  font=("Microsoft YaHei UI", 9)).pack(side="left", padx=3)

        self.btn_hold = tk.Button(top, text="冻结显示", command=self._toggle_hold,
                                  bg="#334155", fg="#E2E8F0", relief="flat", padx=10, pady=3,
                                  font=("Microsoft YaHei UI", 9))
        self.btn_hold.pack(side="left", padx=3)

        self.btn_relay = tk.Button(top, text="⚡ 负载继电器: 关断", command=self._toggle_relay,
                                   bg="#475569", fg="#F8FAFC", relief="flat", padx=12, pady=3,
                                   font=("Microsoft YaHei UI", 9, "bold"))
        self.btn_relay.pack(side="left", padx=(10, 3))

        self.lbl_conn = tk.Label(top, text="● 未连接", bg="#111827", fg="#F87171",
                                 font=("Microsoft YaHei UI", 10, "bold"))
        self.lbl_conn.pack(side="right", padx=6)

        # ---------------- 主体左右分栏 ----------------
        main = tk.Frame(self.root, bg="#0F172A", padx=12, pady=8)
        main.pack(fill="both", expand=True)

        left = tk.Frame(main, bg="#0F172A", width=430)
        left.pack(side="left", fill="y", padx=(0, 10))
        left.pack_propagate(False)

        right = tk.Frame(main, bg="#0F172A")
        right.pack(side="left", fill="both", expand=True)

        # ---- 左上: 1:1 虚拟 OLED 镜像屏 ----
        oled_card, oled_body, oled_hdr = self._make_card(left, "OLED 128×64 实时同步镜像 (SSD1306)", "#38BDF8")
        oled_card.pack(fill="x", pady=(0, 10))

        self.lbl_oled_badge = tk.Label(oled_hdr, text="0x7A", bg="#162032", fg="#38BDF8",
                                       font=("Consolas", 9, "bold"))
        self.lbl_oled_badge.pack(side="right", padx=8)

        bezel = tk.Frame(oled_body, bg="#020617", padx=8, pady=8,
                         highlightbackground="#38BDF8", highlightthickness=2)
        bezel.pack(pady=(2, 8))
        self.oled_canvas = tk.Canvas(bezel, width=OLED_W * OLED_SCALE, height=OLED_H * OLED_SCALE,
                                     bg="#060A12", highlightthickness=0)
        self.oled_canvas.pack()
        self.oled_item = self.oled_canvas.create_image(0, 0, anchor="nw")

        pg_bar = tk.Frame(oled_body, bg="#1E293B")
        pg_bar.pack(fill="x")
        self.page_btns = []
        pg_names = ["1/5 总览", "2/5 DC", "3/5 AC", "4/5 RAW", "5/5 SE/键"]
        for idx, name in enumerate(pg_names):
            b = tk.Button(pg_bar, text=name, command=lambda i=idx: self._select_local_page(i),
                          bg="#334155", fg="#E2E8F0", relief="flat", padx=4, pady=3,
                          font=("Microsoft YaHei UI", 8))
            b.pack(side="left", expand=True, fill="x", padx=2)
            self.page_btns.append(b)
        self._highlight_page_btn()

        # ---- 左下: 50Hz AC 示波器 ----
        scope_card, scope_body, scope_hdr = self._make_card(left, "AC 10 kSPS 实时波形 (ADCA 差分)", "#2DD4BF")
        scope_card.pack(fill="both", expand=True)

        tk.Checkbutton(scope_hdr, text="自动抓波(2s)", variable=self.auto_wave_var,
                       bg="#162032", fg="#94A3B8", selectcolor="#0F172A",
                       activebackground="#162032", activeforeground="#E2E8F0",
                       font=("Microsoft YaHei UI", 8)).pack(side="right", padx=6)

        self.scope_canvas = tk.Canvas(scope_body, width=396, height=225, bg="#060B14",
                                      highlightbackground="#334155", highlightthickness=1)
        self.scope_canvas.pack(fill="both", expand=True)
        self.lbl_scope_info = tk.Label(scope_body, text="点击「抓取波形 (W)」查看 1 个完整 50Hz 周期 (200点)",
                                       bg="#1E293B", fg="#94A3B8", font=("Consolas", 9))
        self.lbl_scope_info.pack(anchor="w", pady=(6, 0))

        # ---- 右上: DC 采样板卡片 ----
        dc_card, dc_body, dc_hdr = self._make_card(right, "采样板 1 · 直流差分通道 (ADCD · J21 Pin1/3 & 5/7)", "#F59E0B")
        dc_card.pack(fill="x", pady=(0, 10))
        self.lbl_dc_cal = tk.Label(dc_hdr, text="CAL OK", bg="#162032", fg="#4ADE80",
                                   font=("Consolas", 9, "bold"))
        self.lbl_dc_cal.pack(side="right", padx=8)

        dc_grid = tk.Frame(dc_body, bg="#1E293B")
        dc_grid.pack(fill="x")
        self.lbl_dc_v = self._big_metric(dc_grid, 0, "直流电压 (V)", "0.000", "V", "#FBBF24")
        self.lbl_dc_i = self._big_metric(dc_grid, 1, "直流电流 (A)", "0.000", "A", "#38BDF8")
        self.lbl_dc_p = self._big_metric(dc_grid, 2, "直流功率 (W)", "0.00", "W", "#A78BFA")

        self.lbl_dc_sub = tk.Label(dc_body, text="原始差分 Vd: +0.00 mV   |   窗口峰峰值 Vpp: 0 LSB",
                                   bg="#1E293B", fg="#94A3B8", font=("Consolas", 10))
        self.lbl_dc_sub.pack(anchor="w", pady=(6, 0))

        # ---- 右中: AC 采样板卡片 ----
        ac_card, ac_body, ac_hdr = self._make_card(right, "采样板 2 · 交流差分通道 (ADCA J3 Pin9/6 · ADCB J3 Pin8/5)", "#34D399")
        ac_card.pack(fill="x", pady=(0, 10))
        self.lbl_ac_cal = tk.Label(ac_hdr, text="POS-HALF RMS", bg="#162032", fg="#34D399",
                                   font=("Consolas", 9, "bold"))
        self.lbl_ac_cal.pack(side="right", padx=8)

        ac_grid = tk.Frame(ac_body, bg="#1E293B")
        ac_grid.pack(fill="x")
        self.lbl_ac_v = self._big_metric(ac_grid, 0, "交流电压有效值", "0.00", "Vrms", "#34D399")
        self.lbl_ac_i = self._big_metric(ac_grid, 1, "交流电流有效值", "0.000", "Arms", "#60A5FA")
        self.lbl_ac_p, self.lbl_ac_f = self._big_metric(
            ac_grid, 2, "交流视在功率 (VA)", "0.00", "VA", "#A78BFA",
            sub_text="实测工频: 0.00 Hz", sub_color="#F472B6"
        )

        self.lbl_ac_sub1 = tk.Label(ac_body, text="正半周RMS: 0.000 mV  |  全波AC_RMS: 0.000 mV  |  均值: +0.00 mV",
                                    bg="#1E293B", fg="#94A3B8", font=("Consolas", 9))
        self.lbl_ac_sub1.pack(anchor="w", pady=(6, 0))
        self.lbl_ac_sub2 = tk.Label(ac_body, text="正峰 Vpk+: +0.0 mV   |  负峰 Vpk-: -0.0 mV   |  电流底噪: 0.000 mV",
                                    bg="#1E293B", fg="#94A3B8", font=("Consolas", 9))
        self.lbl_ac_sub2.pack(anchor="w", pady=(2, 0))

        rly_bar = tk.Frame(ac_body, bg="#0F172A", padx=10, pady=6,
                           highlightbackground="#334155", highlightthickness=1)
        rly_bar.pack(fill="x", pady=(8, 0))
        self.lbl_rly_state = tk.Label(rly_bar, text="● 交流负载继电器 (80P-42 / GPIO95): 已关断 (LOW)",
                                      bg="#0F172A", fg="#94A3B8", font=("Microsoft YaHei UI", 9, "bold"))
        self.lbl_rly_state.pack(side="left")
        tk.Button(rly_bar, text="关断 (0)", command=lambda: self._set_relay(False),
                  bg="#B91C1C", fg="#FFFFFF", relief="flat", padx=10, pady=2,
                  font=("Microsoft YaHei UI", 9, "bold")).pack(side="right", padx=(4, 0))
        tk.Button(rly_bar, text="接通 (1)", command=lambda: self._set_relay(True),
                  bg="#15803D", fg="#FFFFFF", relief="flat", padx=10, pady=2,
                  font=("Microsoft YaHei UI", 9, "bold")).pack(side="right", padx=(4, 0))
        tk.Checkbutton(rly_bar, text="退出自动断开", variable=self.safe_off_var,
                       bg="#0F172A", fg="#94A3B8", selectcolor="#1E293B",
                       activebackground="#0F172A", activeforeground="#E2E8F0",
                       font=("Microsoft YaHei UI", 8)).pack(side="right", padx=6)

        # ---- 右下: 8 脚单端电压 + 4 按键状态 + 系统信息 ----
        io_card, io_body, _ = self._make_card(right, "8 脚单端对地电压 (12-bit SE) 与外置 4 按键状态", "#A78BFA")
        io_card.pack(fill="both", expand=True)

        se_frame = tk.Frame(io_body, bg="#1E293B")
        se_frame.pack(fill="x", pady=(0, 8))
        pin_names = [
            ("D0 (DC V+)", 0, 0), ("D1 (DC V-)", 0, 1), ("D2 (DC I+)", 0, 2), ("D3 (DC I-)", 0, 3),
            ("A2 (AC V+)", 1, 0), ("A3 (AC V-)", 1, 1), ("B2 (AC I+)", 1, 2), ("B3 (AC I-)", 1, 3),
        ]
        self.se_labels = []
        for title, r, c in pin_names:
            cell = tk.Frame(se_frame, bg="#0F172A", padx=8, pady=5,
                            highlightbackground="#334155", highlightthickness=1)
            cell.grid(row=r, column=c, sticky="nsew", padx=3, pady=3)
            se_frame.columnconfigure(c, weight=1)
            tk.Label(cell, text=title, bg="#0F172A", fg="#94A3B8",
                     font=("Consolas", 8)).pack(anchor="w")
            lv = tk.Label(cell, text="--- mV", bg="#0F172A", fg="#E2E8F0",
                          font=("Consolas", 11, "bold"))
            lv.pack(anchor="w")
            self.se_labels.append(lv)

        key_frame = tk.Frame(io_body, bg="#1E293B")
        key_frame.pack(fill="x", pady=(4, 4))
        tk.Label(key_frame, text="外置按键:", bg="#1E293B", fg="#CBD5E1",
                 font=("Microsoft YaHei UI", 9, "bold")).pack(side="left", padx=(0, 8))
        self.key_badges = []
        k_defs = ["K1 (Pin15/切页)", "K2 (Pin17/去皮)", "K3 (Pin18/冻结)", "K4 (Pin19/清零)"]
        for kd in k_defs:
            lb = tk.Label(key_frame, text=f"○ {kd}", bg="#0F172A", fg="#94A3B8",
                          padx=8, pady=4, font=("Microsoft YaHei UI", 8),
                          highlightbackground="#334155", highlightthickness=1)
            lb.pack(side="left", padx=3, expand=True, fill="x")
            self.key_badges.append(lb)

        self.lbl_sys = tk.Label(io_body, text="系统信息: 等待连接读取 INFO (?)",
                                bg="#1E293B", fg="#64748B", font=("Consolas", 9))
        self.lbl_sys.pack(anchor="w", pady=(8, 0))

        # ---------------- 底部状态栏 ----------------
        bot = tk.Frame(self.root, bg="#0B1120", pady=4, padx=12)
        bot.pack(fill="x")
        self.lbl_status = tk.Label(bot, text="就绪 · 115200 8N1", bg="#0B1120", fg="#94A3B8",
                                   font=("Consolas", 9))
        self.lbl_status.pack(side="left")
        self.lbl_rate = tk.Label(bot, text="0.0 Hz | 0 pkts", bg="#0B1120", fg="#38BDF8",
                                 font=("Consolas", 9))
        self.lbl_rate.pack(side="right")

    def _big_metric(self, parent, col, title, val, unit, color, sub_text=None, sub_color="#94A3B8"):
        box = tk.Frame(parent, bg="#0F172A", padx=10, pady=8,
                       highlightbackground="#334155", highlightthickness=1)
        box.grid(row=0, column=col, sticky="nsew", padx=4)
        parent.columnconfigure(col, weight=1)
        tk.Label(box, text=title, bg="#0F172A", fg="#94A3B8",
                 font=("Microsoft YaHei UI", 9)).pack(anchor="w")
        row = tk.Frame(box, bg="#0F172A")
        row.pack(anchor="w", pady=(2, 0))
        lbl = tk.Label(row, text=val, bg="#0F172A", fg=color,
                       font=("Consolas", 22, "bold"))
        lbl.pack(side="left")
        tk.Label(row, text=f" {unit}", bg="#0F172A", fg="#94A3B8",
                 font=("Consolas", 10)).pack(side="left", pady=(8, 0))
        if sub_text is not None:
            sub_lbl = tk.Label(box, text=sub_text, bg="#0F172A", fg=sub_color,
                               font=("Microsoft YaHei UI", 9, "bold"))
            sub_lbl.pack(anchor="w", pady=(2, 0))
            return lbl, sub_lbl
        return lbl

    def _highlight_page_btn(self):
        for i, b in enumerate(self.page_btns):
            if i == self.page:
                b.configure(bg="#0284C7", fg="#FFFFFF")
            else:
                b.configure(bg="#334155", fg="#CBD5E1")

    def _select_local_page(self, idx):
        self.page = idx
        self._highlight_page_btn()
        self._redraw_oled()

    def _refresh_ports(self, auto_select=False):
        ports = list(serial.tools.list_ports.comports())
        items = [f"{p.device} - {p.description}" for p in ports]
        self.port_cb["values"] = items
        if not items:
            self.port_var.set("")
            return
        if auto_select or not self.port_var.get():
            best = 0
            for i, p in enumerate(ports):
                if "XDS100" in (p.description or "").upper() or p.device.upper() == "COM18":
                    best = i
                    break
            self.port_cb.current(best)

    def _auto_connect_on_start(self):
        val = self.port_var.get()
        if val and ("XDS100" in val.upper() or val.startswith("COM18")):
            self._connect()

    def _toggle_connect(self):
        if self.ser and self.ser.is_open:
            self._disconnect()
        else:
            self._connect()

    def _connect(self):
        sel = self.port_var.get().strip()
        if not sel:
            messagebox.showwarning("提示", "未检测到可用串口，请点击「刷新」重试。")
            return
        port = sel.split(" - ")[0].strip()
        try:
            self.ser = serial.Serial(port, 115200, timeout=0.2)
            self.stop_evt.clear()
            self.rx_thread = threading.Thread(target=self._rx_worker, daemon=True)
            self.rx_thread.start()
            self.btn_conn.configure(text="断开连接", bg="#DC2626")
            self.lbl_conn.configure(text=f"● 已连接 {port}", fg="#4ADE80")
            self.lbl_status.configure(text=f"已连接 {port} @ 115200 8N1")
            # 连接后自动拉取系统信息与 8 脚单端电压
            self.root.after(150, lambda: self._send_cmd("?"))
            self.root.after(350, lambda: self._send_cmd("S"))
        except Exception as e:
            messagebox.showerror("串口打开失败", f"无法打开 {port}：\n{e}")

    def _disconnect(self):
        self.stop_evt.set()
        if self.ser:
            try:
                self.ser.close()
            except Exception:
                pass
            self.ser = None
        self.btn_conn.configure(text="连接串口", bg="#0284C7")
        self.lbl_conn.configure(text="● 未连接", fg="#F87171")
        self.lbl_status.configure(text="已断开")

    def _send_cmd(self, ch: str):
        if self.ser and self.ser.is_open:
            try:
                self.ser.write(ch.encode("ascii"))
            except Exception as e:
                self.lbl_status.configure(text=f"发送失败: {e}")

    def _cmd_next_page(self):
        if self.ser and self.ser.is_open:
            self._send_cmd("P")
        else:
            self._select_local_page((self.page + 1) % 5)

    def _cmd_wave(self):
        if not (self.ser and self.ser.is_open):
            return
        self.wave_buf = []
        self._send_cmd("W")

    def _toggle_hold(self):
        self.state["hold"] = not self.state["hold"]
        self.btn_hold.configure(
            text="恢复实时" if self.state["hold"] else "冻结显示",
            bg="#D97706" if self.state["hold"] else "#334155",
        )
        self._redraw_oled()

    def _set_relay(self, on: bool):
        if not (self.ser and self.ser.is_open):
            messagebox.showwarning("未连接", "请先连接开发板串口 (COM18)。")
            return
        self._send_cmd("1" if on else "0")

    def _toggle_relay(self):
        self._set_relay(not self.state["relay"])

    def _rx_worker(self):
        buf = b""
        while not self.stop_evt.is_set() and self.ser and self.ser.is_open:
            try:
                chunk = self.ser.read(512)
                if not chunk:
                    continue
                buf += chunk
                while b"\n" in buf:
                    raw, buf = buf.split(b"\n", 1)
                    line = raw.decode("ascii", errors="ignore").strip()
                    if line:
                        self.rx_queue.put(line)
            except Exception as e:
                self.rx_queue.put(f"__ERR__:{e}")
                break

    def _poll_queue(self):
        updated = False
        try:
            while True:
                line = self.rx_queue.get_nowait()
                if line.startswith("__ERR__:"):
                    self._disconnect()
                    self.lbl_status.configure(text=f"串口中断: {line[8:]}")
                    break
                if self._parse_line(line):
                    updated = True
        except queue.Empty:
            pass

        if updated:
            self._update_widgets()
            self._redraw_oled()

        now = time.time()
        if self.auto_wave_var.get() and self.ser and self.ser.is_open:
            if (now - self.last_auto_wave) >= 2.0 and not self.wave_capturing:
                self.last_auto_wave = now
                self._cmd_wave()

        self.root.after(40, self._poll_queue)

    def _parse_line(self, line: str) -> bool:
        if line.startswith("WAVE_BEGIN"):
            self.wave_capturing = True
            self.wave_buf = []
            return False
        if line.startswith("WAVE_END"):
            self.wave_capturing = False
            if self.wave_buf:
                self.wave_v = [pt[0] for pt in self.wave_buf]
                self.wave_i = [pt[1] for pt in self.wave_buf]
                self._redraw_scope()
            return False
        if self.wave_capturing:
            parts = line.split(",")
            if len(parts) >= 5:
                try:
                    self.wave_buf.append((float(parts[2]), float(parts[4])))
                except ValueError:
                    pass
            return False

        if line.startswith("PAGE="):
            try:
                self.page = int(line.split("=", 1)[1]) % 5
                self._highlight_page_btn()
                return True
            except ValueError:
                return False

        if line.startswith("RELAY="):
            self.state["relay"] = (line.split("=", 1)[1].strip() == "1")
            return True

        if line.startswith("INFO,"):
            m_oled = re.search(r"OLED=(OK|NONE)\((0x[0-9A-Fa-f]+)\)", line)
            if m_oled:
                self.state["oled_ok"] = (m_oled.group(1) == "OK")
                self.state["oled_addr"] = m_oled.group(2)
            for key, pat in [("dc_cal", r"DC_CAL=(\d+)"), ("ac_cal", r"AC_CAL=(\d+)")]:
                m = re.search(pat, line)
                if m:
                    self.state[key] = int(m.group(1))
            self.lbl_sys.configure(text=f"系统信息: {line[5:]}")
            self.lbl_oled_badge.configure(
                text=f"{'OK ' if self.state['oled_ok'] else 'NO '}{self.state['oled_addr']}",
                fg="#4ADE80" if self.state["oled_ok"] else "#F87171",
            )
            return True

        if line.startswith("SE_DC,"):
            vals = re.findall(r"=([-\d.]+)", line)
            if len(vals) >= 8:
                self.state["se"] = [float(v) for v in vals[:8]]
                return True
            return False

        if line.startswith("DATA,") or line.startswith("SNAP,"):
            if self.state["hold"]:
                return False
            kv = dict(re.findall(r"([A-Za-z0-9_]+)=([0-9A-Fa-fx.+-]+)", line))
            try:
                self.state["dcv"] = float(kv.get("DCV", self.state["dcv"]))
                self.state["dci"] = float(kv.get("DCI", self.state["dci"]))
                self.state["dcvd"] = float(kv.get("DCVd_mV", self.state["dcvd"]))
                self.state["dcvpp"] = int(float(kv.get("DCVpp", self.state["dcvpp"])))
                self.state["acv"] = float(kv.get("ACV", self.state["acv"]))
                self.state["aci"] = float(kv.get("ACI", self.state["aci"]))
                self.state["acv_ac"] = float(kv.get("ACVrmsAC_mV", self.state["acv_ac"]))
                self.state["acv_pos"] = float(kv.get("ACVrmsPOS_mV", kv.get("ACVrmsTOT_mV", self.state["acv_pos"])))
                self.state["acv_mean"] = float(kv.get("ACVmean_mV", self.state["acv_mean"]))
                self.state["acv_min"] = float(kv.get("ACVmin_mV", self.state["acv_min"]))
                self.state["acv_max"] = float(kv.get("ACVmax_mV", self.state["acv_max"]))
                self.state["aci_rms"] = float(kv.get("ACIrms_mV", self.state["aci_rms"]))
                self.state["freq"] = float(kv.get("F", self.state["freq"]))
                if "KEYS" in kv:
                    self.state["keys"] = int(kv["KEYS"], 16)
                if "RLY" in kv:
                    self.state["relay"] = (int(kv["RLY"]) != 0)
            except ValueError:
                return False

            now = time.time()
            self.pkt_count += 1
            self.pkt_times.append(now)
            self.pkt_times = [t for t in self.pkt_times if now - t <= 3.0]
            hz = (len(self.pkt_times) - 1) / (self.pkt_times[-1] - self.pkt_times[0]) if len(self.pkt_times) > 1 else 0.0
            self.lbl_rate.configure(text=f"{hz:.1f} Hz | {self.pkt_count} pkts")
            self.lbl_status.configure(text=line[:110])
            return True

        return False

    def _update_widgets(self):
        s = self.state
        self.lbl_dc_v.configure(text=f"{s['dcv']:.3f}")
        self.lbl_dc_i.configure(text=f"{s['dci']:.3f}")
        self.lbl_dc_p.configure(text=f"{s['dcv'] * s['dci']:.2f}")
        self.lbl_dc_sub.configure(text=f"原始差分 Vd: {s['dcvd']:+.2f} mV   |   窗口峰峰值 Vpp: {s['dcvpp']} LSB")

        self.lbl_ac_v.configure(text=f"{s['acv']:.2f}")
        self.lbl_ac_i.configure(text=f"{s['aci']:.3f}")
        self.lbl_ac_p.configure(text=f"{s['acv'] * s['aci']:.2f}")
        self.lbl_ac_f.configure(text=f"实测工频: {s['freq']:.2f} Hz")
        self.lbl_ac_sub1.configure(
            text=f"正半周RMS: {s['acv_pos']:.3f} mV  |  全波AC_RMS: {s['acv_ac']:.3f} mV  |  均值: {s['acv_mean']:+.2f} mV"
        )
        clip_tag = " [负峰压缩]" if s["acv_min"] < -380.0 else ""
        self.lbl_ac_sub2.configure(
            text=f"正峰 Vpk+: {s['acv_max']:+.1f} mV  |  负峰 Vpk-: {s['acv_min']:+.1f} mV{clip_tag}  |  电流底噪: {s['aci_rms']:.3f} mV"
        )

        if s["relay"]:
            self.btn_relay.configure(text="⚡ 负载继电器: 已接通", bg="#16A34A", fg="#FFFFFF")
            self.lbl_rly_state.configure(text="● 交流负载继电器 (80P-42 / GPIO95): 已接通 (HIGH)", fg="#4ADE80")
        else:
            self.btn_relay.configure(text="⚡ 负载继电器: 关断", bg="#475569", fg="#F8FAFC")
            self.lbl_rly_state.configure(text="● 交流负载继电器 (80P-42 / GPIO95): 已关断 (LOW)", fg="#94A3B8")

        for i, lv in enumerate(self.se_labels):
            v = s["se"][i]
            if v > 1.0:
                color = "#4ADE80" if 150.0 <= v <= 2850.0 else "#F87171"
                lv.configure(text=f"{v:.1f} mV", fg=color)

        km = s["keys"]
        k_defs = ["K1 (Pin15/切页)", "K2 (Pin17/去皮)", "K3 (Pin18/冻结)", "K4 (Pin19/清零)"]
        for i, lb in enumerate(self.key_badges):
            pressed = ((km >> i) & 1) == 0
            if pressed:
                lb.configure(text=f"● {k_defs[i]}", bg="#14532D", fg="#86EFAC")
            else:
                lb.configure(text=f"○ {k_defs[i]}", bg="#0F172A", fg="#94A3B8")

    def _redraw_oled(self):
        self.voled.render_page(self.page, self.state)
        self.voled.to_photo(self.oled_img_1x)
        self.oled_img_3x = self.oled_img_1x.zoom(OLED_SCALE, OLED_SCALE)
        self.oled_canvas.itemconfig(self.oled_item, image=self.oled_img_3x)

    def _redraw_scope(self):
        c = self.scope_canvas
        c.delete("all")
        w = int(c.winfo_width() or 396)
        h = int(c.winfo_height() or 225)
        if w < 100:
            w, h = 396, 225

        # 网格
        for gx in range(1, 10):
            x = w * gx / 10
            c.create_line(x, 0, x, h, fill="#1E293B", dash=(2, 4))
        for gy in range(1, 6):
            y = h * gy / 6
            c.create_line(0, y, w, y, fill="#1E293B", dash=(2, 4))
        mid_y = h / 2
        c.create_line(0, mid_y, w, mid_y, fill="#475569")

        if not self.wave_v:
            c.create_text(w / 2, h / 2, text="点击顶部「抓取波形 (W)」显示实时 50Hz 波形",
                          fill="#64748B", font=("Microsoft YaHei UI", 10))
            return

        vmax = max(abs(min(self.wave_v)), abs(max(self.wave_v)), 50.0)
        scale_mv = max(100.0, ((int(vmax / 100.0) + 1) * 100.0))

        # AMC1311 负半周削顶参考线 (-429 mV)
        if scale_mv >= 429.0:
            y_clip = mid_y - (-429.0 / scale_mv) * (h * 0.44)
            c.create_line(0, y_clip, w, y_clip, fill="#EF4444", dash=(4, 3))
            c.create_text(w - 6, y_clip - 8, anchor="e", text="AMC1311 -429mV 削顶线",
                          fill="#F87171", font=("Microsoft YaHei UI", 8))

        pts = []
        n = len(self.wave_v)
        for i, v in enumerate(self.wave_v):
            x = i * (w - 12) / max(1, n - 1) + 6
            y = mid_y - (v / scale_mv) * (h * 0.44)
            pts.extend((x, y))
        if len(pts) >= 4:
            c.create_line(*pts, fill="#2DD4BF", width=2, smooth=False)

        c.create_text(8, 10, anchor="nw", text=f"+{scale_mv:.0f} mV", fill="#94A3B8", font=("Consolas", 8))
        c.create_text(8, h - 10, anchor="sw", text=f"-{scale_mv:.0f} mV", fill="#94A3B8", font=("Consolas", 8))
        self.lbl_scope_info.configure(
            text=f"已抓取 {n} 点 (20ms) | Vmax={max(self.wave_v):+.1f} mV | Vmin={min(self.wave_v):+.1f} mV"
        )

    def _on_close(self):
        if self.safe_off_var.get() and self.ser and self.ser.is_open:
            try:
                self.ser.write(b"0")
                time.sleep(0.05)
            except Exception:
                pass
        self._disconnect()
        self.root.destroy()


def main():
    root = tk.Tk()
    MonitorApp(root)
    root.mainloop()


if __name__ == "__main__":
    main()
