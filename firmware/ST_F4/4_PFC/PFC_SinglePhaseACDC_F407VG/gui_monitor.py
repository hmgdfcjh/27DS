#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
单相整流器上位机监控 GUI
串口命令对应 serial_debug.c 中的命令集
"""

import threading
import time
import re
import tkinter as tk
from tkinter import ttk, messagebox, scrolledtext
from datetime import datetime

try:
    import serial
    import serial.tools.list_ports
except ImportError:
    raise RuntimeError("pyserial not installed. Run: pip install pyserial")

SERIAL_BAUD = 115200
POLL_CYCLE_MS = 667   # 2秒内3组查询 (2000/3)
CMD_GAP_MS = 250      # 组内 adc→status 间隔


class RectifierGUI:
    def __init__(self, root):
        self.root = root
        self.root.title("单相整流器监控")
        self.root.geometry("980x620")
        self.root.minsize(900, 560)

        self.ser = None
        self.running = False
        self.rx_buffer = ""
        self.connected = False
        self._adc_calc = {}
        self._pending_cmds = ["adc", "status"]
        self._cmd_idx = 0
        self._last_port = ""
        self._reconnect_timer = None

        self._build_ui()
        self._poll_step()

    # ===================== UI 构建 =====================

    def _build_ui(self):
        # ---- 顶部串口栏 ----
        top = ttk.Frame(self.root, padding=6)
        top.pack(fill=tk.X)

        ttk.Label(top, text="端口:").pack(side=tk.LEFT)
        self.port_var = tk.StringVar()
        self.port_combo = ttk.Combobox(top, textvariable=self.port_var, width=12)
        self.port_combo['values'] = self._scan_ports()
        self.port_combo.pack(side=tk.LEFT, padx=4)
        ttk.Button(top, text="刷新", command=self._refresh_ports, width=5).pack(side=tk.LEFT)

        ttk.Label(top, text="波特:").pack(side=tk.LEFT, padx=(12, 0))
        ttk.Label(top, text=str(SERIAL_BAUD)).pack(side=tk.LEFT)

        self.btn_connect = ttk.Button(top, text="连接", command=self._toggle_connect, width=8)
        self.btn_connect.pack(side=tk.LEFT, padx=12)

        self.lbl_conn = ttk.Label(top, text="● 未连接", foreground="red")
        self.lbl_conn.pack(side=tk.LEFT)

        # ---- 主体三栏 ----
        body = ttk.Frame(self.root, padding=4)
        body.pack(fill=tk.BOTH, expand=True)

        # 左栏：控制
        left = ttk.LabelFrame(body, text="控制", padding=8)
        left.pack(side=tk.LEFT, fill=tk.Y)

        # 继电器组
        ttk.Label(left, text="继电器控制", font=("", 10, "bold")).pack(anchor=tk.W, pady=(0, 4))

        relay_frame = ttk.LabelFrame(left, text="交流输入组", padding=4)
        relay_frame.pack(fill=tk.X, pady=2)
        r1 = ttk.Frame(relay_frame); r1.pack(fill=tk.X)
        ttk.Button(r1, text="AC1 ON",  command=lambda: self._send("relay ac1 on"),  width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)
        ttk.Button(r1, text="AC1 OFF", command=lambda: self._send("relay ac1 off"), width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)
        r2 = ttk.Frame(relay_frame); r2.pack(fill=tk.X)
        ttk.Button(r2, text="AC2 ON",  command=lambda: self._send("relay ac2 on"),  width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)
        ttk.Button(r2, text="AC2 OFF", command=lambda: self._send("relay ac2 off"), width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)

        ch_frame = ttk.LabelFrame(left, text="单通道", padding=4)
        ch_frame.pack(fill=tk.X, pady=4)
        for ch in range(1, 5):
            rf = ttk.Frame(ch_frame); rf.pack(fill=tk.X, pady=1)
            ttk.Label(rf, text=f"CH{ch}", width=4).pack(side=tk.LEFT)
            ttk.Button(rf, text="ON",  command=lambda c=ch: self._send(f"relay {c} on"),  width=4).pack(side=tk.LEFT, padx=2)
            ttk.Button(rf, text="OFF", command=lambda c=ch: self._send(f"relay {c} off"), width=4).pack(side=tk.LEFT, padx=2)

        misc_frame = ttk.Frame(left); misc_frame.pack(fill=tk.X, pady=2)
        ttk.Button(misc_frame, text="ALL ON",  command=lambda: self._send("relay all on"),  width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)
        ttk.Button(misc_frame, text="ALL OFF", command=lambda: self._send("relay all off"), width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)

        ttk.Separator(left, orient=tk.HORIZONTAL).pack(fill=tk.X, pady=8)

        # 系统控制
        ttk.Label(left, text="系统控制", font=("", 10, "bold")).pack(anchor=tk.W, pady=(0, 4))
        sys_frame = ttk.Frame(left); sys_frame.pack(fill=tk.X)
        ttk.Button(sys_frame, text="START", command=lambda: self._send("start"), width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)
        ttk.Button(sys_frame, text="STOP",  command=lambda: self._send("stop"),  width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)
        sys2 = ttk.Frame(left); sys2.pack(fill=tk.X, pady=2)
        ttk.Button(sys2, text="CLEAR", command=lambda: self._send("clear"), width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)
        ttk.Button(sys2, text="RESET", command=self._do_reset, width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)
        sys3 = ttk.Frame(left); sys3.pack(fill=tk.X, pady=2)
        ttk.Button(sys3, text="PROT ON",  command=lambda: self._send("protect on"),  width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)
        ttk.Button(sys3, text="PROT OFF", command=lambda: self._send("protect off"), width=8).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)

        ttk.Separator(left, orient=tk.HORIZONTAL).pack(fill=tk.X, pady=8)

        # 目标电压
        ttk.Label(left, text="目标电压 (V)", font=("", 10, "bold")).pack(anchor=tk.W)
        tgt_frame = ttk.Frame(left); tgt_frame.pack(fill=tk.X, pady=2)
        self.tgt_var = tk.StringVar(value="12")
        ttk.Entry(tgt_frame, textvariable=self.tgt_var, width=8).pack(side=tk.LEFT)
        ttk.Button(tgt_frame, text="设置", command=self._set_target, width=6).pack(side=tk.LEFT, padx=4)

        # PD2继电器
        ttk.Separator(left, orient=tk.HORIZONTAL).pack(fill=tk.X, pady=8)
        ttk.Label(left, text="PD2 继电器", font=("", 10, "bold")).pack(anchor=tk.W)
        pd2_frame = ttk.Frame(left); pd2_frame.pack(fill=tk.X)
        ttk.Button(pd2_frame, text="ON",  command=lambda: self._send("relay on"),  width=6).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)
        ttk.Button(pd2_frame, text="OFF", command=lambda: self._send("relay off"), width=6).pack(side=tk.LEFT, expand=True, fill=tk.X, padx=1)

        # ---- 中栏：数据 ----
        mid = ttk.LabelFrame(body, text="实时数据", padding=8)
        mid.pack(side=tk.LEFT, fill=tk.BOTH, expand=True, padx=4)

        # 状态栏
        self.status_vars = {}
        status_frame = ttk.LabelFrame(mid, text="状态", padding=4)
        status_frame.pack(fill=tk.X, pady=(0, 6))
        for i, key in enumerate(["output", "pwm", "protect", "fault", "pf", "relay", "state"]):
            ttk.Label(status_frame, text=key.upper()+":").grid(row=0, column=i*2, sticky=tk.W, padx=2)
            v = tk.StringVar(value="--")
            self.status_vars[key] = v
            ttk.Label(status_frame, textvariable=v, width=8).grid(row=0, column=i*2+1, sticky=tk.W)

        # ADC 数据表
        adc_frame = ttk.LabelFrame(mid, text="ADC 采样", padding=4)
        adc_frame.pack(fill=tk.BOTH, expand=True)

        cols = ("ch", "raw", "pin", "calc")
        self.adc_tree = ttk.Treeview(adc_frame, columns=cols, show="headings", height=5)
        self.adc_tree.heading("ch", text="通道")
        self.adc_tree.heading("raw", text="Raw")
        self.adc_tree.heading("pin", text="Pin (V)")
        self.adc_tree.heading("calc", text="计算值")
        self.adc_tree.column("ch", width=80, anchor=tk.CENTER)
        self.adc_tree.column("raw", width=100, anchor=tk.CENTER)
        self.adc_tree.column("pin", width=100, anchor=tk.CENTER)
        self.adc_tree.column("calc", width=120, anchor=tk.CENTER)
        self.adc_tree.pack(fill=tk.BOTH, expand=True)
        self.adc_iids = []
        for ch_name in ["CH0 PA0(AC)", "CH1 PA1(I)", "CH2 PA2(DC)", "CH3 PA3(--)"]:
            iid = self.adc_tree.insert("", tk.END, text=ch_name, values=(ch_name, "--", "--", "--"))
            self.adc_iids.append(iid)

        # OLED 屏幕显示
        oled_frame = ttk.LabelFrame(mid, text="OLED 屏幕", padding=4)
        oled_frame.pack(fill=tk.X, pady=(6, 0))
        self.oled_vars = {}
        for key, label, w in [("ac", "AC IN", 18), ("dc", "DC OUT", 18), ("st", "STATE", 8), ("fl", "FAULT", 12)]:
            ttk.Label(oled_frame, text=label+":", font=("", 9, "bold")).pack(side=tk.LEFT, padx=(4, 2))
            v = tk.StringVar(value="--")
            self.oled_vars[key] = v
            ttk.Label(oled_frame, textvariable=v, font=("Consolas", 11, "bold"), width=w).pack(side=tk.LEFT, padx=(0, 10))

        # 系统参数
        param_frame = ttk.LabelFrame(mid, text="系统参数", padding=4)
        param_frame.pack(fill=tk.X, pady=(6, 0))
        self.param_vars = {}
        for key, label in [("target", "目标电压"), ("feedback", "反馈电压"), ("modulation", "调制比")]:
            ttk.Label(param_frame, text=label+":").pack(side=tk.LEFT, padx=(8, 2))
            v = tk.StringVar(value="--")
            self.param_vars[key] = v
            ttk.Label(param_frame, textvariable=v, width=10).pack(side=tk.LEFT)

        # ---- 右栏：日志 ----
        right = ttk.LabelFrame(body, text="串口日志", padding=4)
        right.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)

        self.log_text = scrolledtext.ScrolledText(right, width=40, height=20, font=("Consolas", 9))
        self.log_text.pack(fill=tk.BOTH, expand=True)
        self.log_text.configure(state=tk.DISABLED)

        log_btn_frame = ttk.Frame(right); log_btn_frame.pack(fill=tk.X, pady=(4, 0))
        ttk.Button(log_btn_frame, text="清空日志", command=self._clear_log).pack(side=tk.LEFT)
        self.auto_scroll_var = tk.IntVar(value=1)
        ttk.Checkbutton(log_btn_frame, text="自动滚动", variable=self.auto_scroll_var).pack(side=tk.LEFT, padx=8)

    # ===================== 串口 =====================

    def _scan_ports(self):
        return [p.device for p in serial.tools.list_ports.comports()]

    def _refresh_ports(self):
        self.port_combo['values'] = self._scan_ports()

    def _toggle_connect(self):
        if self.connected:
            self._disconnect(start_reconnect=False)
            if self._reconnect_timer:
                self.root.after_cancel(self._reconnect_timer)
                self._reconnect_timer = None
                self._log(">>> Auto-reconnect stopped")
        else:
            self._connect()

    def _connect(self, port=None):
        if port is None:
            port = self.port_var.get().strip()
        if not port:
            return
        self._last_port = port
        try:
            if self.ser:
                try: self.ser.close()
                except: pass
            self.ser = serial.Serial(port, SERIAL_BAUD, timeout=0, write_timeout=1)
            self.ser.setDTR(False)
            self.ser.setRTS(False)
            self.connected = True
            self.running = True
            self.rx_buffer = ""
            self._pending_cmds = ["adc", "status"]
            self._cmd_idx = 0
            self.btn_connect.config(text="断开")
            self.lbl_conn.config(text="● 已连接 " + port, foreground="green")
            self.port_var.set(port)
            self._log(f">>> Connected {port} @ {SERIAL_BAUD} (DTR/RTS off)")
            # 停止重连定时器
            if self._reconnect_timer:
                self.root.after_cancel(self._reconnect_timer)
                self._reconnect_timer = None
            t = threading.Thread(target=self._rx_thread, daemon=True)
            t.start()
            self.root.after(800, self._start_polling)
        except Exception as e:
            self._log(f"!!! Connect failed: {e}")
            self._start_reconnect()

    def _disconnect(self, start_reconnect=True):
        self.running = False
        if self.ser:
            try:
                self.ser.close()
            except:
                pass
            self.ser = None
        self.connected = False
        self.btn_connect.config(text="连接")
        self.lbl_conn.config(text="● 未连接", foreground="red")
        self._log(">>> Disconnected")
        if start_reconnect:
            self._start_reconnect()

    def _start_reconnect(self):
        if self._reconnect_timer:
            return
        self._log(">>> Auto-reconnect enabled, retrying every 2s...")
        self._reconnect_timer = self.root.after(2000, self._reconnect_loop)

    def _reconnect_loop(self):
        if self.connected:
            self._reconnect_timer = None
            return
        if not self._last_port:
            self._last_port = self.port_var.get().strip()
        if self._last_port:
            self._log(f">>> Reconnecting {self._last_port}...")
            self._connect(port=self._last_port)
        if not self.connected:
            self._reconnect_timer = self.root.after(2000, self._reconnect_loop)
        else:
            self._reconnect_timer = None

    def _rx_thread(self):
        while self.running and self.ser:
            try:
                waiting = self.ser.in_waiting
                if waiting:
                    data = self.ser.read(waiting)
                    text = data.decode("ascii", errors="replace")
                    self.rx_buffer += text
                    self.root.after(0, self._process_rx)
                else:
                    time.sleep(0.03)
            except (serial.SerialException, OSError):
                self.root.after(0, self._on_serial_lost)
                break
            except Exception:
                time.sleep(0.1)

    def _on_serial_lost(self):
        if self.connected:
            self._log("!!! Serial port lost, reconnecting...")
            self._disconnect(start_reconnect=True)

    def _process_rx(self):
        while True:
            m = re.match(r"([^\n\r]*)[\r\n]+", self.rx_buffer)
            if not m:
                break
            line = m.group(1).strip()
            self.rx_buffer = self.rx_buffer[m.end():]
            if line and line != ">":
                self._log(line)
                self._parse_line(line)

    def _send(self, cmd):
        if not self.connected or not self.ser:
            return
        try:
            self.ser.write((cmd + "\r").encode("ascii"))
            self._log(f"<<< {cmd}")
        except Exception as e:
            self._log(f"!!! Send error: {e}")

    def _do_reset(self):
        if messagebox.askyesno("确认", "确定要复位单片机吗？"):
            self._send("reset")

    def _set_target(self):
        try:
            val = float(self.tgt_var.get())
            if val < 5 or val > 68:
                messagebox.showwarning("范围", "电压范围 5~68V")
                return
            self._send(f"target {val:.1f}")
        except ValueError:
            messagebox.showerror("错误", "请输入有效数字")

    # ===================== 定时轮询 =====================

    def _poll_step(self):
        if not self.connected:
            self._cmd_idx = 0
            self.root.after(POLL_CYCLE_MS, self._poll_step)
            return
        if self._cmd_idx < len(self._pending_cmds):
            self._send(self._pending_cmds[self._cmd_idx])
            self._cmd_idx += 1
            self.root.after(CMD_GAP_MS, self._poll_step)
        else:
            self._cmd_idx = 0
            self.root.after(POLL_CYCLE_MS - CMD_GAP_MS, self._poll_step)

    # ===================== 解析 =====================

    def _parse_line(self, line):
        # ADC: CH0 raw=30240 pin=24.3950V
        m = re.match(r"CH(\d+)\s+raw=(\d+)\s+pin=([-\d.]+)V", line)
        if m:
            ch = int(m.group(1))
            raw = m.group(2)
            pin = m.group(3)
            if ch < 4:
                calc = self._adc_calc.get(ch, "--")
                iid = self.adc_iids[ch]
                self.adc_tree.item(iid, values=(self.adc_tree.item(iid, "text"), raw, pin, calc))
            return

        # calculated: v1=0.182 v2=-0.034 v3=-0.045 v4=-6.905
        m = re.match(r"calculated:\s+v1=([-\d.]+)\s+v2=([-\d.]+)\s+v3=([-\d.]+)\s+v4=([-\d.]+)", line)
        if m:
            vals = [m.group(i) for i in range(1, 5)]
            self._adc_calc = {}
            for i, v in enumerate(vals):
                self._adc_calc[i] = float(v)
                iid = self.adc_iids[i]
                cur = self.adc_tree.item(iid, "values")
                self.adc_tree.item(iid, values=(cur[0], cur[1], cur[2], v))
            return

        # [STATUS] output=STOP pwm=OFF protect=ON fault=0 pf=OFF
        m = re.match(r"\[STATUS\]\s+output=(\w+)\s+pwm=(\w+)\s+protect=(\w+)\s+fault=(\d+)\s+pf=(\w+)", line)
        if m:
            self.status_vars["output"].set(m.group(1))
            self.status_vars["pwm"].set(m.group(2))
            self.status_vars["protect"].set(m.group(3))
            self.status_vars["fault"].set(m.group(4))
            self.status_vars["pf"].set(m.group(5))
            return

        # fault_text=none, relay=OFF state=0
        m = re.match(r"fault_text=(\w+).*relay=(\w+)\s+state=(\d+)", line)
        if m:
            self.status_vars["relay"].set(m.group(2))
            self.status_vars["state"].set(m.group(3))
            return

        # target=12.000V feedback=0.010V modulation=1.0000
        m = re.match(r"target=([-\d.]+)V\s+feedback=([-\d.]+)V\s+modulation=([-\d.]+)", line)
        if m:
            self.param_vars["target"].set(m.group(1) + "V")
            self.param_vars["feedback"].set(m.group(2) + "V")
            self.param_vars["modulation"].set(m.group(3))
            return

        # oled=AC:12.34 DC:5.67 ST:0 FL:0x00
        m = re.match(r"oled=AC:([-\d.]+)\s+DC:([-\d.]+)\s+ST:(\d+)\s+FL:0x([0-9A-Fa-f]+)", line)
        if m:
            nst = int(m.group(3))
            st_map = {0: "STOP", 1: "PWM", 2: "RELAY", 3: "FAULT"}
            self.oled_vars["ac"].set(m.group(1) + "V")
            self.oled_vars["dc"].set(m.group(2) + "V")
            self.oled_vars["st"].set(st_map.get(nst, "?"))
            self.oled_vars["fl"].set("0x" + m.group(4).upper())
            return

        # PD0_START=..., PD1_PWM_SD=...
        # 忽略，不解析

    # ===================== 日志 =====================

    def _log(self, text):
        ts = datetime.now().strftime("%H:%M:%S")
        self.log_text.configure(state=tk.NORMAL)
        self.log_text.insert(tk.END, f"[{ts}] {text}\n")
        if self.auto_scroll_var.get():
            self.log_text.see(tk.END)
        # 限制行数
        lines = int(self.log_text.index("end-1c").split(".")[0])
        if lines > 500:
            self.log_text.delete("1.0", f"{lines-500}.0")
        self.log_text.configure(state=tk.DISABLED)

    def _clear_log(self):
        self.log_text.configure(state=tk.NORMAL)
        self.log_text.delete("1.0", tk.END)
        self.log_text.configure(state=tk.DISABLED)

    def on_close(self):
        if self._reconnect_timer:
            self.root.after_cancel(self._reconnect_timer)
        self._disconnect(start_reconnect=False)
        self.root.destroy()


def main():
    root = tk.Tk()
    app = RectifierGUI(root)
    root.protocol("WM_DELETE_WINDOW", app.on_close)
    root.mainloop()


if __name__ == "__main__":
    main()
