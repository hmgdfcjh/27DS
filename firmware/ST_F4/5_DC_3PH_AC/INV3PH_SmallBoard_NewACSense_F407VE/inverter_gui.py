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
    "RUN", "RELAY", "VLOOP", "F", "REF", "U1", "UV", "VW", "UW",
    "AMP", "GU", "GV", "GW", "AMPTEST", "LOADTEST",
    "CCR_U", "CCR_V", "CCR_W", "PI", "INT",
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
                rows[0] = "VOLTAGE ADC     "
                rows[1] = "PC0 BASE:1.4990"
                rows[2] = "PA1 BASE:1.5000"
                rows[3] = "CURRENT:OFF    "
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
        self.root.title("DC-AC 三相逆变上位机")
        self.root.geometry("1100x680")
        self.root.minsize(960, 600)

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

    # ---- UI ----

    def _build_ui(self):
        # Row 1: serial connection
        top = ttk.Frame(self.root)
        top.pack(fill=tk.X, padx=6, pady=3)

        ttk.Label(top, text="串口:").pack(side=tk.LEFT)
        self.port_var = tk.StringVar()
        self.port_cb = ttk.Combobox(top, textvariable=self.port_var, width=14, state="readonly")
        self.port_cb.pack(side=tk.LEFT, padx=3)
        ttk.Button(top, text="刷新", command=self._refresh_ports).pack(side=tk.LEFT, padx=2)
        ttk.Label(top, text="波特率:").pack(side=tk.LEFT, padx=(6, 0))
        self.baud_var = tk.StringVar(value=str(BAUDRATE))
        ttk.Combobox(top, textvariable=self.baud_var, width=7, state="readonly",
                     values=["9600", "38400", "57600", "115200", "230400"]).pack(side=tk.LEFT, padx=3)
        self.connect_btn = ttk.Button(top, text="连接", command=self._toggle_connect)
        self.connect_btn.pack(side=tk.LEFT, padx=6)
        self.conn_state = ttk.Label(top, text="● 未连接", foreground="gray")
        self.conn_state.pack(side=tk.LEFT, padx=4)

        self.auto_poll_var = tk.IntVar(value=1)
        ttk.Checkbutton(top, text="自动刷新", variable=self.auto_poll_var,
                        command=self._toggle_poll).pack(side=tk.LEFT, padx=(10, 0))

        ttk.Button(top, text="重启GUI", command=self._restart_gui).pack(side=tk.RIGHT, padx=2)

        # Row 2: controls — start/stop/reset | freq | volt
        ctrl = ttk.Frame(self.root)
        ctrl.pack(fill=tk.X, padx=6, pady=3)

        ttk.Button(ctrl, text="启动 start", command=lambda: self._send("start")).pack(side=tk.LEFT, padx=2)
        ttk.Button(ctrl, text="停止 stop", command=self._stop_with_delayed_relay_off).pack(side=tk.LEFT, padx=2)
        ttk.Button(ctrl, text="继电器ON", command=lambda: self._send("relay=1")).pack(side=tk.LEFT, padx=2)
        ttk.Button(ctrl, text="继电器OFF", command=lambda: self._send("relay=0")).pack(side=tk.LEFT, padx=2)
        ttk.Button(ctrl, text="复位 reset", command=self._reset_mcu).pack(side=tk.LEFT, padx=2)

        ttk.Separator(ctrl, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=8)

        ttk.Label(ctrl, text="频率Hz:").pack(side=tk.LEFT)
        self.freq_var = tk.StringVar(value="50")
        ttk.Entry(ctrl, textvariable=self.freq_var, width=5).pack(side=tk.LEFT, padx=2)
        ttk.Button(ctrl, text="设置", command=lambda: self._send("freq=" + self.freq_var.get())).pack(side=tk.LEFT, padx=2)

        ttk.Separator(ctrl, orient=tk.VERTICAL).pack(side=tk.LEFT, fill=tk.Y, padx=8)

        ttk.Label(ctrl, text="目标电压V:").pack(side=tk.LEFT)
        self.volt_var = tk.StringVar(value="32")
        ttk.Entry(ctrl, textvariable=self.volt_var, width=5).pack(side=tk.LEFT, padx=2)
        ttk.Button(ctrl, text="设置", command=lambda: self._send("volt=" + self.volt_var.get())).pack(side=tk.LEFT, padx=2)

        # Row 3: colored indicator bar
        self._build_indicators()

        # Row 4: status groups (left) + OLED (right)
        middle = ttk.Frame(self.root)
        middle.pack(fill=tk.BOTH, expand=True, padx=6, pady=3)
        self._build_status_panel(middle)

    def _build_indicators(self):
        bar = ttk.Frame(self.root)
        bar.pack(fill=tk.X, padx=6, pady=2)

        self.run_indicator = tk.Label(bar, text=" 已停止 ", bg="#d9534f", fg="white",
                                      font=("Microsoft YaHei UI", 11, "bold"), padx=10, pady=4)
        self.run_indicator.pack(side=tk.LEFT, padx=3)

        self.relay_indicator = tk.Label(bar, text=" 继电器: 断开 ", bg="#777", fg="white",
                                        font=("Microsoft YaHei UI", 11, "bold"), padx=8, pady=4)
        self.relay_indicator.pack(side=tk.LEFT, padx=3)

        self.vloop_indicator = tk.Label(bar, text=" RMS慢环: 关 ", bg="#777", fg="white",
                                        font=("Microsoft YaHei UI", 11, "bold"), padx=8, pady=4)
        self.vloop_indicator.pack(side=tk.LEFT, padx=3)

        self.error_indicator = tk.Label(bar, text=" 无错误 ", bg="#5cb85c", fg="white",
                                        font=("Microsoft YaHei UI", 11, "bold"), padx=8, pady=4)
        self.error_indicator.pack(side=tk.LEFT, padx=3)

        self.error_detail = ttk.Label(bar, text="", foreground="#a00",
                                      font=("Microsoft YaHei UI", 10))
        self.error_detail.pack(side=tk.LEFT, padx=6)

    def _build_status_panel(self, parent):
        # Status groups + OLED side by side
        top = ttk.Frame(parent)
        top.pack(fill=tk.BOTH, expand=True)

        status_frame = ttk.Labelframe(top, text="实时状态")
        status_frame.pack(side=tk.LEFT, fill=tk.BOTH, expand=True, padx=(0, 4))
        self._build_status_grid(status_frame)

        oled_frame = ttk.Labelframe(top, text="OLED 屏幕预览")
        oled_frame.configure(width=270)
        oled_frame.pack_propagate(False)
        oled_frame.pack(side=tk.RIGHT, fill=tk.Y, padx=(4, 0))
        self._build_oled_preview(oled_frame)

        # Log
        log_frame = ttk.Labelframe(parent, text="串口日志")
        log_frame.pack(fill=tk.BOTH, pady=(3, 0))
        self._build_log(log_frame)

    def _build_status_grid(self, parent):
        self.fields = {}
        groups = [
            ("运行与目标", [
                ("RUN", "运行状态"),
                ("RELAY", "继电器(PD15)"),
                ("VLOOP", "RMS慢速补偿"),
                ("F", "频率 Hz"),
                ("REF", "目标电压 V"),
            ]),
            ("实测输出", [
                ("U1", "线电压 RMS V"),
                ("UV", "UV RMS V"),
                ("VW", "VW RMS V"),
                ("UW", "UW RMS V"),
            ]),
            ("新采样模块校准", [
                ("OFFSET1", "PC0 实际偏置 V"),
                ("OFFSET2", "PA1 实际偏置 V"),
                ("GAIN1", "PC0 增益"),
                ("GAIN2", "PA1 增益"),
                ("OFFSET_READY", "校准完成"),
            ]),
            ("ADC 状态", [
                ("VREF", "ADC 参考电压 V"),
                ("RAW1", "PC0 原始范围"),
                ("RAW2", "PA1 原始范围"),
            ]),
        ]

        for gi, (gname, items) in enumerate(groups):
            gf = ttk.Labelframe(parent, text=gname)
            gf.grid(row=gi // 2, column=gi % 2,
                    sticky="nsew", padx=4, pady=4)
            for i, (key, label) in enumerate(items):
                ttk.Label(gf, text=label + ":",
                          font=("Microsoft YaHei UI", 10)).grid(
                    row=i, column=0, sticky="w", padx=4, pady=2)
                val_lbl = ttk.Label(gf, text="--", font=("Consolas", 13, "bold"),
                                    foreground="#0066aa")
                val_lbl.grid(row=i, column=1, sticky="w", padx=4, pady=2)
                self.fields[key] = val_lbl
        parent.grid_columnconfigure(0, weight=1)
        parent.grid_columnconfigure(1, weight=1)
        parent.grid_rowconfigure(0, weight=1)
        parent.grid_rowconfigure(1, weight=1)

    def _build_oled_preview(self, parent):
        wrap = ttk.Frame(parent)
        wrap.pack(padx=6, pady=6, anchor="nw")
        screen = tk.Label(wrap, text="", bg="#0f380f", fg="#9bbc0f",
                          font=("Consolas", 12, "bold"), justify=tk.LEFT,
                          padx=12, pady=8, borderwidth=3, relief="ridge")
        screen.pack(anchor="w")
        self.oled_label = screen
        self.oled_info = ttk.Label(parent, text="", foreground="#666",
                                   font=("Microsoft YaHei UI", 9))
        self.oled_info.pack(anchor="w", padx=6)
        self._update_oled_preview()

    def _build_log(self, parent):
        self.log_text = scrolledtext.ScrolledText(parent, height=8, font=("Consolas", 9),
                                                  wrap=tk.WORD, state="disabled")
        self.log_text.pack(fill=tk.BOTH, expand=True, padx=4, pady=4)
        bar = ttk.Frame(parent)
        bar.pack(fill=tk.X, padx=4, pady=(0, 4))
        ttk.Button(bar, text="清空日志", command=self._clear_log).pack(side=tk.LEFT)

    # ---- serial / data ----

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

    def _set_freq(self, f):
        self.freq_var.set(str(int(f)))
        self._send("freq=%d" % int(f))

    def _stop_with_delayed_relay_off(self):
        if self._send("stop"):
            self.root.after(500, self._relay_off_after_stop)

    def _relay_off_after_stop(self):
        if self.link.is_open():
            self._send("relay=0")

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
        self.relay_indicator.config(text=" 继电器: 断开 ", bg="#777")
        self.vloop_indicator.config(text=" RMS慢环: 关 ", bg="#777")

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
                self.status["RAW1"] = (str(self.status["RAW1_MIN"]) + ".." +
                                       str(self.status["RAW1_MAX"]))
            if "RAW2_MIN" in self.status and "RAW2_MAX" in self.status:
                self.status["RAW2"] = (str(self.status["RAW2_MIN"]) + ".." +
                                       str(self.status["RAW2_MAX"]))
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

        relay = extract_num(self.status.get("RELAY", "0"))
        if relay == "1":
            self.relay_indicator.config(text=" 继电器: 接通 ", bg="#2a8a2a")
        else:
            self.relay_indicator.config(text=" 继电器: 断开 ", bg="#777")

        vloop = extract_num(self.status.get("VLOOP", "0"))
        if vloop == "1":
            self.vloop_indicator.config(text=" RMS慢环: 开 ", bg="#2a8a2a")
        else:
            self.vloop_indicator.config(text=" RMS慢环: 关 ", bg="#777")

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
        self.oled_info.config(text="页: %s  %s  锁:%s  位:%d" %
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
