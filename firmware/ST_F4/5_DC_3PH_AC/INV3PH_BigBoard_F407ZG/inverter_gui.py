import threading
import queue
import re
import time
from datetime import datetime

try:
    import serial
    from serial.tools import list_ports
except ImportError:
    print("缺少 pyserial，请执行: pip install pyserial")
    raise

import tkinter as tk
from tkinter import ttk, scrolledtext, messagebox

BAUDRATE = 115200
POLL_INTERVAL_MS = 800

MENU_ROWS = ["1:FREQ", "2:", "3:ADC", "4:"]

FREQ_MIN = 20.0
FREQ_MAX = 100.0
VOLT_MIN = 5.0
VOLT_MAX = 35.0

STATUS_FIELDS = [
    "RUN", "VLOOP", "F", "REF", "U1", "I1", "UV", "VW", "UW",
    "AMP", "GU", "GV", "GW", "AMPTEST", "LOADTEST",
    "CCR_U", "CCR_V", "CCR_W", "I_OUT", "LOAD_FACTOR", "FF", "PI", "INT",
    "OFFSET1", "OFFSET2", "GAIN1", "GAIN2", "VREF", "OFFSET_READY",
    "RAW1_MIN", "RAW1_MAX", "RAW2_MIN", "RAW2_MAX",
]


def extract_num(val):
    if val is None:
        return ""
    m = re.match(r'^[-+]?\d*\.?\d+', str(val))
    return m.group(0) if m else str(val)


def parse_tokens(line):
    result = {}
    for m in re.finditer(r'([A-Za-z_][A-Za-z0-9_()]*)\s*=\s*(\S+)', line):
        result[m.group(1).upper()] = m.group(2)
    return result


class OledState:
    def __init__(self):
        self.page = 0
        self.in_subpage = False
        self.frequency_locked = True
        self.selected_digit = 2

    def reset(self):
        self.page = 0
        self.in_subpage = False
        self.frequency_locked = True
        self.selected_digit = 2

    def apply_key(self, key, on_freq_change=None):
        if key == 6:
            if self.in_subpage:
                self.in_subpage = False
            return
        if not self.in_subpage:
            if key == 1:
                self.page = (self.page + 1) & 0x03
            elif key == 2:
                self.page = 3 if self.page == 0 else self.page - 1
            elif key == 5:
                self.in_subpage = True
                self.frequency_locked = True
                self.selected_digit = 2
            return
        if self.page == 0:
            if key == 3:
                self.frequency_locked = not self.frequency_locked
            elif self.frequency_locked:
                if key == 1:
                    self.selected_digit = (self.selected_digit + 1) % 3
                elif key == 2:
                    self.selected_digit = 2 if self.selected_digit == 0 else self.selected_digit - 1
            else:
                if key in (1, 2) and on_freq_change:
                    on_freq_change(key, self.selected_digit)

    def render(self, frequency_hz):
        rows = [" " * 16 for _ in range(4)]
        if not self.in_subpage:
            for i in range(4):
                rows[i] = (">" if i == self.page else " ") + MENU_ROWS[i]
            rows = [r.ljust(16) for r in rows]
        else:
            if self.page == 0:
                f = int(frequency_hz) if frequency_hz is not None else 0
                rows[0] = ("FREQ:%03dHz" % f).ljust(16)
                rows[1] = ("LOCK:%d" % (1 if self.frequency_locked else 0)).ljust(16)
                digit_disp = list("DIGIT:   ")
                pos = 7 + min(self.selected_digit, 2)
                if pos < 16:
                    digit_disp[pos] = '^'
                rows[2] = ("".join(digit_disp)).ljust(16)
                rows[3] = ("K3:UNLOCK      " if self.frequency_locked
                           else "K3:LOCK K1+ K2-")
            elif self.page == 2:
                rows[0] = "AD              "
                rows[1] = "CH1:            "
                rows[2] = "CH2:            "
                rows[3] = "CH3:            "
            else:
                rows[0] = "EMPTY PAGE      "
                rows[1] = " " * 16
                rows[2] = " " * 16
                rows[3] = " " * 16
        return "\n".join(rows)


class SerialLink:
    def __init__(self):
        self.serial = None
        self._running = False
        self._thread = None
        self.recv_queue = queue.Queue()
        self._buf = bytearray()

    def open(self, port, baudrate):
        self.serial = serial.Serial(port, baudrate, timeout=0.2)
        self._running = True
        self._buf = bytearray()
        self._thread = threading.Thread(target=self._reader, daemon=True)
        self._thread.start()

    def close(self):
        self._running = False
        if self._thread:
            self._thread.join(timeout=1.0)
            self._thread = None
        if self.serial:
            try:
                self.serial.close()
            except Exception:
                pass
            self.serial = None

    def is_open(self):
        return self.serial is not None and self.serial.is_open

    def send(self, cmd):
        if self.is_open():
            try:
                self.serial.write((cmd + "\r\n").encode('ascii'))
                return True
            except Exception:
                return False
        return False

    def _reader(self):
        while self._running and self.serial and self.serial.is_open:
            try:
                chunk = self.serial.read(64)
            except Exception:
                break
            if not chunk:
                continue
            self._buf += chunk
            while b'\n' in self._buf:
                line, self._buf = self._buf.split(b'\n', 1)
                line = line.rstrip(b'\r')
                try:
                    text = line.decode('ascii', errors='replace')
                except Exception:
                    text = ''
                self.recv_queue.put(text)


class InverterGUI:
    def __init__(self, root):
        self.root = root
        self.root.title("DC-AC 三相逆变上位机  (USART3 115200 8N1)")
        self.root.geometry("1720x1080")
        self.root.minsize(1400, 900)

        self.link = SerialLink()
        self.status = {}
        self.oled = OledState()
        self.last_error = ""
        self.last_error_time = ""
        self.error_count = 0
        self.auto_poll = True
        self.current_frequency = 50.0

        self._build_ui()
        self._refresh_ports()
        self._poll_recv()
        self._poll_status()

        self.root.protocol("WM_DELETE_WINDOW", self._on_close)

    def _build_ui(self):
        top = ttk.Frame(self.root)
        top.pack(fill=tk.X, padx=8, pady=5)

        ttk.Label(top, text="串口:").pack(side=tk.LEFT)
        self.port_var = tk.StringVar()
        self.port_cb = ttk.Combobox(top, textvariable=self.port_var, width=18, state="readonly")
        self.port_cb.pack(side=tk.LEFT, padx=4)
        ttk.Button(top, text="刷新端口", command=self._refresh_ports).pack(side=tk.LEFT, padx=4)
        ttk.Label(top, text="波特率:").pack(side=tk.LEFT, padx=(8, 0))
        self.baud_var = tk.StringVar(value=str(BAUDRATE))
        ttk.Combobox(top, textvariable=self.baud_var, width=8, state="readonly",
                     values=["9600", "38400", "57600", "115200", "230400"]).pack(side=tk.LEFT, padx=4)
        self.connect_btn = ttk.Button(top, text="连接", command=self._toggle_connect)
        self.connect_btn.pack(side=tk.LEFT, padx=8)
        self.conn_state = ttk.Label(top, text="● 未连接", foreground="gray")
        self.conn_state.pack(side=tk.LEFT, padx=8)

        self.auto_poll_var = tk.IntVar(value=1)
        ttk.Checkbutton(top, text="自动刷新状态", variable=self.auto_poll_var,
                        command=self._toggle_poll).pack(side=tk.LEFT, padx=(16, 0))

        ttk.Button(top, text="重启GUI", command=self._restart_gui).pack(side=tk.RIGHT, padx=4)

        body = ttk.PanedWindow(self.root, orient=tk.HORIZONTAL)
        body.pack(fill=tk.BOTH, expand=True, padx=8, pady=5)

        left = ttk.Labelframe(body, text="控制命令")
        body.add(left, weight=1)
        right = ttk.Frame(body)
        body.add(right, weight=3)

        self._build_commands(left)
        self._build_status_panel(right)

    def _build_commands(self, parent):
        canvas = tk.Canvas(parent, highlightthickness=0)
        scroll = ttk.Scrollbar(parent, orient=tk.VERTICAL, command=canvas.yview)
        inner = ttk.Frame(canvas)
        inner.bind("<Configure>",
                   lambda e: canvas.configure(scrollregion=canvas.bbox("all")))
        canvas.create_window((0, 0), window=inner, anchor="nw")
        canvas.configure(yscrollcommand=scroll.set)
        canvas.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)
        scroll.pack(side=tk.RIGHT, fill=tk.Y)

        def grp(text, r):
            f = ttk.Labelframe(inner, text=text)
            f.grid(row=r, column=0, sticky="ew", padx=5, pady=4)
            return f

        def btn(parent, text, cmd, side=tk.LEFT, width=None):
            b = ttk.Button(parent, text=text, command=cmd, width=width)
            b.pack(side=side, padx=2, pady=2)
            return b

        f1 = grp("逆变器运行", 0)
        btn(f1, "启动 start", lambda: self._send("start"))
        btn(f1, "停止 stop", lambda: self._send("stop"))
        btn(f1, "运行/停止 key4", lambda: self._send_key(4))
        btn(f1, "复位单片机 reset", self._reset_mcu)

        f2 = grp("状态/帮助", 1)
        btn(f2, "查询状态 status", lambda: self._send("status"))
        btn(f2, "帮助 help", lambda: self._send("help"))
        btn(f2, "自动上报开 stream=1", lambda: self._send("stream=1"))
        btn(f2, "自动上报关 stream=0", lambda: self._send("stream=0"))

        f3 = grp("按键 key1~key6", 2)
        key_row1 = ttk.Frame(f3); key_row1.pack(fill=tk.X, padx=2, pady=2)
        key_row2 = ttk.Frame(f3); key_row2.pack(fill=tk.X, padx=2, pady=2)
        for k in (1, 2, 3):
            btn(key_row1, "key%d" % k, lambda kk=k: self._send_key(kk))
        for k in (4, 5, 6):
            btn(key_row2, "key%d" % k, lambda kk=k: self._send_key(kk))

        f4 = grp("输出频率 freq (20-100Hz)", 3)
        row = ttk.Frame(f4); row.pack(fill=tk.X, padx=2, pady=2)
        self.freq_var = tk.StringVar(value="50")
        ttk.Entry(row, textvariable=self.freq_var, width=8).pack(side=tk.LEFT)
        btn(row, "设置", lambda: self._send("freq=" + self.freq_var.get()))
        row2 = ttk.Frame(f4); row2.pack(fill=tk.X, padx=2, pady=2)
        for f in (40, 50, 60):
            btn(row2, "%dHz" % f, lambda ff=f: self._set_freq(ff))
        row3 = ttk.Frame(f4); row3.pack(fill=tk.X, padx=2, pady=2)
        ttk.Label(row3, text="上报周期 period ms:").pack(side=tk.LEFT)
        self.period_var = tk.StringVar(value="500")
        ttk.Entry(row3, textvariable=self.period_var, width=6).pack(side=tk.LEFT, padx=2)
        btn(row3, "设置", lambda: self._send("period=" + self.period_var.get()))

        f5 = grp("目标电压 volt (5-35V RMS)", 4)
        row = ttk.Frame(f5); row.pack(fill=tk.X, padx=2, pady=2)
        self.volt_var = tk.StringVar(value="32")
        ttk.Entry(row, textvariable=self.volt_var, width=8).pack(side=tk.LEFT)
        btn(row, "设置", lambda: self._send("volt=" + self.volt_var.get()))

        f6 = grp("闭环/测试调节", 5)
        row = ttk.Frame(f6); row.pack(fill=tk.X, padx=2, pady=2)
        self.vloop_btn = ttk.Button(row, text="电压闭环 vloop=0/1", command=self._toggle_vloop)
        self.vloop_btn.pack(side=tk.LEFT, padx=2)
        row2 = ttk.Frame(f6); row2.pack(fill=tk.X, padx=2, pady=2)
        ttk.Label(row2, text="amptest(0.80-1.05):").pack(side=tk.LEFT)
        self.amptest_var = tk.StringVar(value="1.000")
        ttk.Entry(row2, textvariable=self.amptest_var, width=7).pack(side=tk.LEFT, padx=2)
        btn(row2, "设置", lambda: self._send("amptest=" + self.amptest_var.get()))
        row3 = ttk.Frame(f6); row3.pack(fill=tk.X, padx=2, pady=2)
        ttk.Label(row3, text="loadtest(1.000-1.030):").pack(side=tk.LEFT)
        self.loadtest_var = tk.StringVar(value="1.0000")
        ttk.Entry(row3, textvariable=self.loadtest_var, width=7).pack(side=tk.LEFT, padx=2)
        btn(row3, "设置", lambda: self._send("loadtest=" + self.loadtest_var.get()))

        f7 = grp("ADC 校准", 6)
        for label, varname, default, cmd_prefix in (
            ("vgain1(1-100):", "vgain1_var", "32.5", "vgain1="),
            ("vgain2(1-100):", "vgain2_var", "32.5", "vgain2="),
            ("adcvref(2.8-3.6):", "adcvref_var", "3.3", "adcvref="),
        ):
            r = ttk.Frame(f7); r.pack(fill=tk.X, padx=2, pady=2)
            ttk.Label(r, text=label).pack(side=tk.LEFT)
            v = tk.StringVar(value=default)
            setattr(self, varname, v)
            ttk.Entry(r, textvariable=v, width=8).pack(side=tk.LEFT, padx=2)
            btn(r, "设置", lambda p=cmd_prefix, vv=v: self._send(p + vv.get()))

        f8 = grp("调压率测试", 7)
        btn(f8, "空载 mark0", lambda: self._send("mark0"))
        btn(f8, "满载 mark2", lambda: self._send("mark2"))
        btn(f8, "计算 regulation", lambda: self._send("regulation"))

    def _build_status_panel(self, parent):
        top = ttk.Frame(parent)
        top.pack(fill=tk.BOTH, expand=True)

        status_frame = ttk.Labelframe(top, text="实时状态")
        status_frame.pack(side=tk.LEFT, fill=tk.BOTH, expand=True, padx=(0, 4))
        self._build_status_grid(status_frame)

        oled_frame = ttk.Labelframe(top, text="OLED 屏幕预览")
        oled_frame.configure(width=320)
        oled_frame.pack_propagate(False)
        oled_frame.pack(side=tk.RIGHT, fill=tk.Y, padx=(4, 0))
        self._build_oled_preview(oled_frame)

        log_frame = ttk.Labelframe(parent, text="串口日志 / 错误")
        log_frame.pack(fill=tk.BOTH, pady=(4, 0))
        self._build_log(log_frame)

    def _build_status_grid(self, parent):
        indicator = ttk.Frame(parent)
        indicator.pack(fill=tk.X, padx=6, pady=6)

        self.run_indicator = tk.Label(indicator, text=" 已停止 ", bg="#d9534f", fg="white",
                                      font=("Microsoft YaHei UI", 16, "bold"), padx=14, pady=6)
        self.run_indicator.pack(side=tk.LEFT, padx=6)

        self.vloop_indicator = tk.Label(indicator, text=" 电压闭环: 关 ", bg="#777", fg="white",
                                        font=("Microsoft YaHei UI", 14, "bold"), padx=10, pady=6)
        self.vloop_indicator.pack(side=tk.LEFT, padx=6)

        self.error_indicator = tk.Label(indicator, text=" 无错误 ", bg="#5cb85c", fg="white",
                                        font=("Microsoft YaHei UI", 14, "bold"), padx=10, pady=6)
        self.error_indicator.pack(side=tk.LEFT, padx=6)

        self.error_detail = ttk.Label(indicator, text="", foreground="#a00",
                                      font=("Microsoft YaHei UI", 12))
        self.error_detail.pack(side=tk.LEFT, padx=8)

        inner = ttk.Frame(parent)
        inner.pack(fill=tk.BOTH, expand=True, padx=6, pady=4)

        self.fields = {}
        groups = [
            ("运行与目标", [
                ("RUN", "运行状态"),
                ("VLOOP", "电压闭环(保护)"),
                ("F", "输出频率 Hz"),
                ("REF", "目标线电压 RMS V"),
            ]),
            ("实测输出", [
                ("U1", "线电压 RMS V"),
                ("I1", "线电流 RMS A"),
                ("UV", "UV RMS V"),
                ("VW", "VW RMS V"),
                ("UW(DERIVED)", "UW(推算) RMS V"),
            ]),
            ("调制与增益", [
                ("AMP", "调制度幅度"),
                ("GU", "U相增益"),
                ("GV", "V相增益"),
                ("GW", "W相增益"),
                ("AMPTEST", "幅度测试系数"),
                ("LOADTEST", "负载测试增益"),
            ]),
            ("PWM 比较值", [
                ("CCR_U", "A相 CCR"),
                ("CCR_V", "B相 CCR"),
                ("CCR_W", "C相 CCR"),
            ]),
            ("负载补偿", [
                ("I_OUT", "输出电流 RMS A"),
                ("LOAD_FACTOR", "负载率"),
                ("FF", "电流前馈"),
                ("PI", "PI补偿"),
                ("INT", "积分量"),
            ]),
            ("ADC 校准", [
                ("OFFSET1", "CH1 直流偏置 V"),
                ("OFFSET2", "CH2 直流偏置 V"),
                ("GAIN1", "CH1 增益"),
                ("GAIN2", "CH2 增益"),
                ("VREF", "ADC 参考电压 V"),
                ("OFFSET_READY", "偏置就绪"),
                ("RAW1", "CH1 原始范围"),
                ("RAW2", "CH2 原始范围"),
            ]),
        ]

        for gi, (gname, items) in enumerate(groups):
            gf = ttk.Labelframe(inner, text=gname)
            gf.grid(row=gi // 2, column=gi % 2, sticky="nsew", padx=6, pady=6)
            for i, (key, label) in enumerate(items):
                ttk.Label(gf, text=label + ":",
                          font=("Microsoft YaHei UI", 13)).grid(
                    row=i, column=0, sticky="w", padx=6, pady=3)
                val_lbl = ttk.Label(gf, text="--", font=("Consolas", 16, "bold"),
                                    foreground="#0066aa")
                val_lbl.grid(row=i, column=1, sticky="w", padx=6, pady=3)
                self.fields[key] = val_lbl
        for r in range(3):
            inner.grid_rowconfigure(r, weight=1)
        inner.grid_columnconfigure(0, weight=1)
        inner.grid_columnconfigure(1, weight=1)

    def _build_oled_preview(self, parent):
        wrap = ttk.Frame(parent)
        wrap.pack(padx=10, pady=10, anchor="nw")
        ttk.Label(wrap, text="OLED 屏幕模拟 (基于本上位机发送的按键跟踪, 实际频率取自状态帧 F=)",
                  foreground="#666").pack(anchor="w")
        screen = tk.Label(wrap, text="", bg="#0f380f", fg="#9bbc0f",
                          font=("Consolas", 14, "bold"), justify=tk.LEFT,
                          padx=16, pady=12, borderwidth=4, relief="ridge")
        screen.pack(anchor="w", pady=6)
        self.oled_label = screen
        info = ttk.Frame(parent)
        info.pack(fill=tk.X, padx=10)
        self.oled_info = ttk.Label(info, text="", foreground="#444")
        self.oled_info.pack(anchor="w")
        self._update_oled_preview()

    def _build_log(self, parent):
        self.log_text = scrolledtext.ScrolledText(parent, height=20, font=("Consolas", 10),
                                                  wrap=tk.WORD, state="disabled")
        self.log_text.pack(fill=tk.BOTH, expand=True, padx=6, pady=6)
        bar = ttk.Frame(parent)
        bar.pack(fill=tk.X, padx=6, pady=(0, 6))
        ttk.Button(bar, text="清空日志", command=self._clear_log).pack(side=tk.LEFT)

    def _refresh_ports(self):
        ports = [p.device for p in list_ports.comports()]
        self.port_cb['values'] = ports
        if ports and not self.port_var.get():
            self.port_var.set(ports[0])

    def _toggle_connect(self):
        if self.link.is_open():
            self.link.close()
            self.connect_btn.config(text="连接")
            self.conn_state.config(text="● 未连接", foreground="gray")
        else:
            port = self.port_var.get()
            if not port:
                messagebox.showerror("错误", "请先选择串口")
                return
            try:
                self.link.open(port, int(self.baud_var.get()))
            except Exception as e:
                messagebox.showerror("串口错误", str(e))
                return
            self.connect_btn.config(text="断开")
            self.conn_state.config(text="● 已连接 " + port, foreground="#2a8a2a")

    def _toggle_poll(self):
        self.auto_poll = bool(self.auto_poll_var.get())

    def _poll_status(self):
        if self.auto_poll and self.link.is_open():
            self.link.send("status")
        self.root.after(POLL_INTERVAL_MS, self._poll_status)

    def _send(self, cmd):
        if not self.link.is_open():
            messagebox.showwarning("提示", "请先连接串口")
            return False
        ok = self.link.send(cmd)
        if ok:
            self._log(">> " + cmd, "#0066aa")
        else:
            self._log(">> [发送失败] " + cmd, "#a00")
        return ok

    def _send_key(self, k):
        if self._send("key%d" % k):
            self.oled.apply_key(k, on_freq_change=self._key_freq_change)
            self._update_oled_preview()

    def _key_freq_change(self, key, digit):
        step = 100.0 if digit == 0 else (10.0 if digit == 1 else 1.0)
        new_f = self.current_frequency + (step if key == 1 else -step)
        new_f = max(FREQ_MIN, min(FREQ_MAX, new_f))
        self.current_frequency = new_f
        self.freq_var.set(str(int(new_f)))

    def _set_freq(self, f):
        self.freq_var.set(str(int(f)))
        self._send("freq=%d" % int(f))

    def _toggle_vloop(self):
        cur = self.status.get("VLOOP", "0")
        nxt = "1" if extract_num(cur) == "0" else "0"
        self._send("vloop=" + nxt)

    def _reset_mcu(self):
        if not self.link.is_open():
            messagebox.showwarning("提示", "请先连接串口")
            return
        if not messagebox.askyesno("复位确认", "确定要复位单片机吗？\n复位后 PWM 将停止，所有运行状态会被清空。"):
            return
        self._log(">> reset (复位单片机)", "#a00")
        self.link.send("reset")
        self.oled.reset()
        self._update_oled_preview()
        self.status.clear()
        self._update_status_fields()
        self.run_indicator.config(text=" 已停止 ", bg="#d9534f")
        self.vloop_indicator.config(text=" 电压闭环: 关 ", bg="#777")

    def _poll_recv(self):
        try:
            while True:
                line = self.link.recv_queue.get_nowait()
                self._handle_line(line)
        except queue.Empty:
            pass
        self.root.after(80, self._poll_recv)

    def _handle_line(self, line):
        if not line:
            return
        stripped = line.strip()
        if not stripped:
            return

        if stripped.startswith("ERR:") or stripped.startswith("ERR "):
            self.last_error = stripped
            self.last_error_time = datetime.now().strftime("%H:%M:%S")
            self.error_count += 1
            self._update_error_indicator()
            self._log(stripped, "#c0392b")
            return

        if stripped.startswith("OK:"):
            self._log(stripped, "#2a8a2a")
            self._update_error_indicator(clear=True)
            return

        if stripped.startswith("$"):
            parts = stripped[1:].split(",")
            for key, val in zip(STATUS_FIELDS, parts):
                self.status[key] = val.strip()
            if "RAW1_MIN" in self.status and "RAW1_MAX" in self.status:
                self.status["RAW1"] = str(self.status["RAW1_MIN"]) + ".." + str(self.status["RAW1_MAX"])
            if "RAW2_MIN" in self.status and "RAW2_MAX" in self.status:
                self.status["RAW2"] = str(self.status["RAW2_MIN"]) + ".." + str(self.status["RAW2_MAX"])
            if "F" in self.status:
                try:
                    self.current_frequency = float(extract_num(self.status["F"]))
                except ValueError:
                    pass
            self._update_status_fields()
            self._update_oled_preview()
            self._log(stripped, "#444")
            return

        tokens = parse_tokens(stripped)
        if tokens:
            self.status.update(tokens)
            self._update_status_fields()
            if "F" in tokens:
                try:
                    self.current_frequency = float(extract_num(tokens["F"]))
                except ValueError:
                    pass
            self._update_oled_preview()
            self._log(stripped, "#444")
        else:
            self._log(stripped, "#888")

    def _update_status_fields(self):
        for key, lbl in self.fields.items():
            val = self.status.get(key)
            if val is None:
                lbl.config(text="--")
            else:
                lbl.config(text=str(val))

        run = extract_num(self.status.get("RUN", "0"))
        if run == "1":
            self.run_indicator.config(text=" 运行中 ", bg="#5cb85c")
        else:
            self.run_indicator.config(text=" 已停止 ", bg="#d9534f")

        vloop = extract_num(self.status.get("VLOOP", "0"))
        if vloop == "1":
            self.vloop_indicator.config(text=" 电压闭环: 开 ", bg="#2a8a2a")
        else:
            self.vloop_indicator.config(text=" 电压闭环: 关 ", bg="#777")

    def _update_error_indicator(self, clear=False):
        if clear and self.last_error and not self.last_error.startswith("ERR"):
            return
        if clear or not self.last_error:
            self.error_indicator.config(text=" 无错误 ", bg="#5cb85c")
            self.error_detail.config(text="")
            return
        self.error_indicator.config(text=" 错误 x%d " % self.error_count, bg="#c0392b")
        self.error_detail.config(text="%s [%s]" % (self.last_error, self.last_error_time))

    def _update_oled_preview(self):
        self.oled_label.config(text=self.oled.render(self.current_frequency))
        page_name = ["频率设置", "（空）", "ADC采样", "（空）"][self.oled.page] if not self.oled.in_subpage else \
            ["频率设置", "（空）", "ADC采样", "（空）"][self.oled.page] + " [子界面]"
        state = "子界面" if self.oled.in_subpage else "主菜单"
        self.oled_info.config(text="当前页: %s   状态: %s   锁定: %s   选中位: %d" %
                              (page_name, state, "是" if self.oled.frequency_locked else "否",
                               self.oled.selected_digit))

    def _log(self, text, color="#444"):
        ts = datetime.now().strftime("%H:%M:%S.%f")[:-3]
        self.log_text.config(state="normal")
        self.log_text.insert(tk.END, "[%s] " % ts, ("ts",))
        self.log_text.insert(tk.END, text + "\n", ())
        self.log_text.see(tk.END)
        self.log_text.config(state="disabled")

    def _clear_log(self):
        self.log_text.config(state="normal")
        self.log_text.delete("1.0", tk.END)
        self.log_text.config(state="disabled")

    def _on_close(self):
        if self.link.is_open():
            self.link.close()
        self.root.destroy()

    def _restart_gui(self):
        if not messagebox.askyesno("重启", "确定要重启上位机GUI吗？"):
            return
        if self.link.is_open():
            self.link.close()
        import os
        import subprocess
        import sys
        script = os.path.abspath(__file__)
        subprocess.Popen([sys.executable, script], cwd=os.path.dirname(script))
        self.root.destroy()


def main():
    print("=" * 60)
    print("DC-AC 三相逆变上位机")
    print("默认参数: USART3 115200 8N1, 对应板载 PB10(TX)/PB11(RX)")
    print("依赖: pyserial (pip install pyserial)")
    print("勾选 [自动刷新状态] 可周期获取 ADC/电压/电流等数据")
    print("=" * 60)
    root = tk.Tk()
    try:
        style = ttk.Style()
        if "clam" in style.theme_names():
            style.theme_use("clam")
    except Exception:
        pass
    app = InverterGUI(root)
    root.mainloop()


if __name__ == "__main__":
    main()
