#!/usr/bin/env python3
"""
DC-DC Controller GUI for STM32F407VGT6.
Compact protocol: D,state,mode,freq_kHz,duty%,protect,fault,relay,Vin,Vout,target,ramp,M1V,M1I,mA,M2V,M2I,mA,csense
"""

import sys, threading, time, tkinter as tk
from tkinter import ttk, messagebox
from datetime import datetime

try:
    import serial, serial.tools.list_ports
except ImportError:
    print("pip install pyserial"); sys.exit(1)


class DCDController:
    def __init__(self, root):
        self.root = root
        self.root.title("DC-DC Controller - STM32F407VGT6")
        self.root.geometry("1060x820")
        self.serial_port = None
        self.serial_thread = None
        self.running = False
        self.response_buffer = ""
        self.protect_updating = False
        self.rx_count = 0
        self._build_ui()
        self._refresh_ports()

    def _refresh_ports(self):
        ports = [p.device for p in serial.tools.list_ports.comports()]
        self.port_cb['values'] = ports
        if "COM9" in ports:
            self.port_var.set("COM9")
        elif ports:
            self.port_var.set(ports[0])

    def _build_ui(self):
        s = ttk.Style()
        s.configure("Title.TLabel", font=("Consolas", 14, "bold"))
        s.configure("Med.TLabel", font=("Consolas", 12))
        s.configure("Status.TLabel", font=("Consolas", 11))

        top = ttk.Frame(self.root, padding=8)
        top.pack(fill=tk.X)
        ttk.Label(top, text="DC-DC Controller", style="Title.TLabel").pack(side=tk.LEFT)
        conn = ttk.Frame(top); conn.pack(side=tk.RIGHT)
        ttk.Label(conn, text="Port:").grid(row=0, column=0, padx=2)
        self.port_var = tk.StringVar(value="COM9")
        self.port_cb = ttk.Combobox(conn, textvariable=self.port_var, width=10)
        self.port_cb.grid(row=0, column=1, padx=2)
        ttk.Button(conn, text="Refresh", command=self._refresh_ports).grid(row=0, column=2, padx=2)
        ttk.Label(conn, text="Baud:").grid(row=0, column=3, padx=2)
        self.baud_var = tk.StringVar(value="115200")
        ttk.Combobox(conn, textvariable=self.baud_var, width=8,
                      values=["9600", "38400", "57600", "115200"]).grid(row=0, column=4, padx=2)
        self.connect_btn = ttk.Button(conn, text="Connect", command=self._toggle_connect)
        self.connect_btn.grid(row=0, column=5, padx=4)

        main = ttk.Frame(self.root, padding=8); main.pack(fill=tk.BOTH, expand=True)
        left = ttk.LabelFrame(main, text="Measurements", padding=10); left.pack(side=tk.LEFT, fill=tk.BOTH, expand=True)

        self.vin_var = tk.StringVar(value="--")
        self.iin_var = tk.StringVar(value="--")
        self.vout_var = tk.StringVar(value="--")
        self.iout_var = tk.StringVar(value="--")
        self.target_var = tk.StringVar(value="--")
        self.duty_var = tk.StringVar(value="--")
        self.freq_var = tk.StringVar(value="--")
        self.mode_var = tk.StringVar(value="--")
        self.state_var = tk.StringVar(value="--")
        self.relay_var = tk.StringVar(value="--")
        self.protect_var = tk.StringVar(value="--")
        self.fault_var = tk.StringVar(value="--")
        self.cursense_var = tk.StringVar(value="--")
        self.rx_count_var = tk.StringVar(value="RX: 0")

        rows = [
            ("Input Voltage:", self.vin_var, "Output Voltage:", self.vout_var),
            ("Input Current:", self.iin_var, "Output Current:", self.iout_var),
            ("Target:", self.target_var, "Duty:", self.duty_var),
            ("Frequency:", self.freq_var, "Mode:", self.mode_var),
            ("State:", self.state_var, "Relay:", self.relay_var),
            ("Protection:", self.protect_var, "Fault:", self.fault_var),
            ("Current Sense:", self.cursense_var, "RX Counter:", self.rx_count_var),
        ]
        for r, (l1, v1, l2, v2) in enumerate(rows):
            ttk.Label(left, text=l1, style="Med.TLabel").grid(row=r, column=0, sticky=tk.W, pady=3)
            ttk.Label(left, textvariable=v1, style="Med.TLabel", width=12).grid(row=r, column=1, sticky=tk.W, pady=3)
            if l2:
                ttk.Label(left, text=l2, style="Med.TLabel").grid(row=r, column=2, sticky=tk.W, padx=(15, 0), pady=3)
                ttk.Label(left, textvariable=v2, style="Med.TLabel", width=12).grid(row=r, column=3, sticky=tk.W, pady=3)

        right = ttk.Frame(main, padding=4); right.pack(side=tk.RIGHT, fill=tk.BOTH, expand=True)
        of = ttk.LabelFrame(right, text="OLED Display Mirror", padding=10); of.pack(fill=tk.X, pady=(0, 8))
        self.oled_vars = []
        for _ in range(4):
            v = tk.StringVar(value=" " * 16)
            tk.Label(of, textvariable=v, font=("Consolas", 16, "bold"),
                     bg="#0a0a0a", fg="#00ff00", width=20, anchor=tk.W).pack(fill=tk.X, pady=1)
            self.oled_vars.append(v)

        sf = ttk.LabelFrame(right, text="Protection & Status", padding=10); sf.pack(fill=tk.X, pady=(0, 8))
        self.status_label = ttk.Label(sf, text="Disconnected", style="Status.TLabel", foreground="gray")
        self.status_label.pack()
        self.fault_indicator = tk.Label(sf, text="NO FAULT", font=("Consolas", 16, "bold"),
                                        bg="green", fg="white", width=18)
        self.fault_indicator.pack(pady=4)

        ctrl = ttk.LabelFrame(self.root, text="Control", padding=8); ctrl.pack(fill=tk.X, padx=8, pady=4)
        ttk.Button(ctrl, text="Start PWM", command=lambda: self._send("start")).grid(row=0, column=0, padx=4, pady=4)
        ttk.Button(ctrl, text="Stop PWM", command=lambda: self._send("stop")).grid(row=0, column=1, padx=4)
        ttk.Button(ctrl, text="Clear Fault", command=lambda: self._send("clear")).grid(row=0, column=2, padx=4)
        ttk.Button(ctrl, text="Reset MCU", command=self._do_reset).grid(row=0, column=3, padx=4)
        ttk.Button(ctrl, text="Relay ON", command=lambda: self._send("relay on")).grid(row=0, column=4, padx=4)
        ttk.Button(ctrl, text="Relay OFF", command=lambda: self._send("relay off")).grid(row=0, column=5, padx=4)
        ttk.Label(ctrl, text="Target (V):").grid(row=0, column=6, padx=(16, 2))
        self.target_entry = ttk.Entry(ctrl, width=6); self.target_entry.insert(0, "10")
        self.target_entry.grid(row=0, column=7, padx=2)
        ttk.Button(ctrl, text="Set", command=self._set_target).grid(row=0, column=8, padx=4)
        ttk.Button(ctrl, text="Refresh", command=lambda: self._send("adc")).grid(row=0, column=9, padx=4)

        self.protect_var_cb = tk.BooleanVar(value=True)
        self.protect_cb = tk.Checkbutton(ctrl, text="Protection ON (Debug: uncheck to disable all protections)",
                                         variable=self.protect_var_cb,
                                         command=self._toggle_protection, font=("Consolas", 11, "bold"),
                                         fg="green", activeforeground="green")
        self.protect_cb.grid(row=1, column=0, columnspan=11, padx=4, pady=(6, 2), sticky=tk.W)

        lf = ttk.LabelFrame(self.root, text="Serial Log", padding=4); lf.pack(fill=tk.BOTH, expand=True, padx=8, pady=4)
        self.log_text = tk.Text(lf, height=6, font=("Consolas", 9), state=tk.DISABLED, bg="#1a1a1a", fg="#c0c0c0")
        sb = ttk.Scrollbar(lf, command=self.log_text.yview)
        self.log_text.configure(yscrollcommand=sb.set)
        self.log_text.pack(side=tk.LEFT, fill=tk.BOTH, expand=True); sb.pack(side=tk.RIGHT, fill=tk.Y)

    def _log(self, msg):
        ts = datetime.now().strftime("%H:%M:%S")
        self.log_text.configure(state=tk.NORMAL)
        self.log_text.insert(tk.END, f"[{ts}] {msg}\n")
        self.log_text.see(tk.END)
        self.log_text.configure(state=tk.DISABLED)

    def _toggle_connect(self):
        if self.serial_port and self.serial_port.is_open:
            self._disconnect()
        else:
            self._connect()

    def _connect(self):
        port = self.port_var.get()
        baud = int(self.baud_var.get())
        try:
            self.serial_port = serial.Serial(port, baud, timeout=0.1)
            time.sleep(0.3)
            self.serial_port.read_all()
            self.running = True
            self.response_buffer = ""
            self.rx_count = 0
            self.serial_thread = threading.Thread(target=self._serial_loop, daemon=True)
            self.serial_thread.start()
            self.connect_btn.config(text="Disconnect")
            self.status_label.config(text=f"Connected {port}", foreground="green")
            self._log(f"Connected {port} @ {baud}")
            self.root.after(300, lambda: self._send("adc"))
        except Exception as e:
            messagebox.showerror("Error", str(e))
            self._log(f"Connect failed: {e}")

    def _disconnect(self):
        self.running = False
        if self.serial_thread:
            self.serial_thread.join(timeout=2)
        if self.serial_port and self.serial_port.is_open:
            self.serial_port.close()
        self.serial_port = None
        self.connect_btn.config(text="Connect")
        self.status_label.config(text="Disconnected", foreground="gray")
        self._log("Disconnected")

    def _send(self, cmd):
        if not self.serial_port or not self.serial_port.is_open:
            return
        try:
            self.serial_port.write((cmd + "\r\n").encode())
            self._log(f">>> {cmd}")
        except Exception as e:
            self._log(f"Send error: {e}")

    def _do_reset(self):
        if messagebox.askyesno("Reset", "Reset MCU?"):
            self._send("reset")

    def _set_target(self):
        try:
            self._send(f"target {float(self.target_entry.get())}")
        except ValueError:
            messagebox.showwarning("Error", "Invalid voltage")

    def _toggle_protection(self):
        if self.protect_updating:
            return
        if self.protect_var_cb.get():
            self._send("protect on")
            self.protect_cb.config(text="Protection ON", fg="green", activeforeground="green")
        else:
            self._send("protect off")
            self.protect_cb.config(text="Protection OFF", fg="red", activeforeground="red")

    def _serial_loop(self):
        while self.running and self.serial_port and self.serial_port.is_open:
            try:
                data = self.serial_port.read(1024)
                if data:
                    self.rx_count += len(data)
                    self.rx_count_var.set(f"RX: {self.rx_count}")
                    self.response_buffer += data.decode('ascii', errors='replace')
                    while '\n' in self.response_buffer:
                        line, self.response_buffer = self.response_buffer.split('\n', 1)
                        line = line.strip('\r').strip()
                        if line:
                            self._process_line(line)
            except Exception as e:
                if self.running:
                    pass
                break
            time.sleep(0.01)

    def _process_line(self, line):
        if line.startswith('D,'):
            parts = line[2:].split(',')
            if len(parts) >= 16:
                self._update_ui(parts)
            self.root.after(0, self._log, line)
        else:
            self.root.after(0, self._log, line)

    def _update_ui(self, p):
        state, mode = p[0], p[1]
        freq, duty = p[2], p[3]
        protect, fault, relay = p[4], p[5], p[6]
        vin, vout = p[7], p[8]
        target, ramp = p[9], p[10]
        m1v, m1i, m2v, m2i = p[11], p[12], p[13], p[14]
        csense = p[15]

        if mode == 'BUCK':
            iv, ic, ov, oc = m1v, m1i, m2v, m2i
        else:
            iv, ic, ov, oc = m2v, m2i, m1v, m1i

        self.vin_var.set(f"{iv}V")
        try: self.iin_var.set(f"{int(ic)/1000:.3f}A")
        except: self.iin_var.set(f"{ic}mA")
        self.vout_var.set(f"{ov}V")
        try: self.iout_var.set(f"{int(oc)/1000:.3f}A")
        except: self.iout_var.set(f"{oc}mA")
        self.target_var.set(f"{target}V")
        self.duty_var.set(f"{duty}%")
        try: self.freq_var.set(f"{int(freq)}kHz")
        except: self.freq_var.set(f"{freq}")
        self.mode_var.set(mode)
        self.state_var.set(state)
        self.relay_var.set(relay)
        self.protect_var.set(protect)
        self.fault_var.set(fault)
        self.cursense_var.set(csense)

        self.protect_updating = True
        if protect == 'ON':
            self.protect_var_cb.set(True)
            self.protect_cb.config(text="Protection ON", fg="green", activeforeground="green")
        else:
            self.protect_var_cb.set(False)
            self.protect_cb.config(text="Protection OFF", fg="red", activeforeground="red")
        self.protect_updating = False

        if fault == '1':
            self.fault_indicator.config(text="FAULT LATCHED", bg="red")
        elif state == 'RUN':
            self.fault_indicator.config(text="RUNNING", bg="#006600")
        else:
            self.fault_indicator.config(text="NO FAULT", bg="green")

        self._update_oled(mode, state, target, duty, relay, fault, iv, ic, ov, oc)

    def _update_oled(self, mode, state, target, duty, relay, fault, iv, ic, ov, oc):
        def sf(s):
            try: return float(s)
            except: return 0.0
        def si(s):
            try: return int(s)
            except: return 0

        iv_f, ic_f = sf(iv), si(ic)
        ov_f, oc_f = sf(ov), si(oc)
        t_f = int(sf(target))
        d_f = sf(duty)
        ic_s = '-' if ic_f < 0 else '+'
        oc_s = '-' if oc_f < 0 else '+'

        self.oled_vars[0].set(f"I:{iv_f:05.2f}V {ic_s}{abs(ic_f)/1000:.2f}A".ljust(16))
        self.oled_vars[1].set(f"O:{ov_f:05.2f}V {oc_s}{abs(oc_f)/1000:.2f}A".ljust(16))
        self.oled_vars[2].set(f"{'BUCK' if mode=='BUCK' else 'BST '} T{t_f:02d} D{d_f:04.1f}".ljust(16))
        self.oled_vars[3].set(f"{'RUN ' if state=='RUN' else 'STOP'} R:{'ON' if relay=='ON' else 'OF'} F:{fault}".ljust(16))

    def _poll_timer(self):
        if self.serial_port and self.serial_port.is_open:
            self._send("adc")
        self.root.after(500, self._poll_timer)

    def on_closing(self):
        self.running = False
        if self.serial_port and self.serial_port.is_open:
            self.serial_port.close()
        self.root.destroy()


def main():
    root = tk.Tk()
    app = DCDController(root)
    root.protocol("WM_DELETE_WINDOW", app.on_closing)
    root.after(1000, app._poll_timer)
    root.mainloop()


if __name__ == "__main__":
    main()
