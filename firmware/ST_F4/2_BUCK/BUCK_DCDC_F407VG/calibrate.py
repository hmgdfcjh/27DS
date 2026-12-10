#!/usr/bin/env python3
"""
Voltage sampling module calibration script.
Sweeps power supply 0-60V in 1V steps, reads ADC from MCU,
builds new 61-point LUT tables for both modules.
"""

import serial
import time
import re
import csv
import os

PSU_PORT = 'COM11'
MCU_PORT = 'COM9'
PSU_BAUD = 9600
MCU_BAUD = 115200
SETTLE_TIME = 3.0
MAX_VOLTAGE = 60

def open_ports():
    print(f"Opening PSU on {PSU_PORT}...")
    psu = serial.Serial(PSU_PORT, PSU_BAUD, timeout=1)
    time.sleep(0.3)
    
    print(f"Opening MCU on {MCU_PORT}...")
    mcu = serial.Serial(MCU_PORT, MCU_BAUD, timeout=1)
    time.sleep(0.3)
    
    # Flush any pending data
    mcu.read_all()
    
    return psu, mcu

def send_psu(psu, cmd):
    psu.write((cmd + '\r\n').encode())
    time.sleep(0.3)
    return psu.read_all().decode('ascii', errors='replace').strip()

def read_mcu_adc(mcu):
    mcu.read_all()  # flush
    time.sleep(0.1)
    mcu.write(b'adc\r\n')
    time.sleep(0.8)
    response = mcu.read_all().decode('ascii', errors='replace')
    
    m1_match = re.search(r'M1-V.*?pin=(\d+)mV', response)
    m2_match = re.search(r'M2-V.*?pin=(\d+)mV', response)
    
    pin1 = int(m1_match.group(1)) if m1_match else -1
    pin2 = int(m2_match.group(1)) if m2_match else -1
    
    # Also extract the "real" voltage the MCU calculated
    m1_real = re.search(r'M1-V.*?real=([\d.]+)V', response)
    m2_real = re.search(r'M2-V.*?real=([\d.]+)V', response)
    
    real1 = float(m1_real.group(1)) if m1_real else -1
    real2 = float(m2_real.group(1)) if m2_real else -1
    
    return pin1, pin2, real1, real2

def run_calibration():
    psu, mcu = open_ports()
    
    idn = send_psu(psu, '*IDN?')
    print(f"PSU: {idn}")
    
    # Set current limit to 2A
    send_psu(psu, 'ISET1:2.000')
    
    # Turn on output
    send_psu(psu, 'OUT1')
    print("PSU output ON, starting calibration sweep...")
    print()
    
    results = []
    
    for v in range(0, MAX_VOLTAGE + 1):
        send_psu(psu, f'VSET1:{v:.2f}')
        
        # Wait for settling
        time.sleep(SETTLE_TIME)
        
        # Read actual PSU output voltage
        vout = send_psu(psu, 'VOUT1?')
        
        # Read MCU ADC
        pin1, pin2, real1, real2 = read_mcu_adc(mcu)
        
        results.append({
            'target_v': v,
            'psu_vout': vout,
            'm1_pin_mv': pin1,
            'm2_pin_mv': pin2,
            'm1_real_v': real1,
            'm2_real_v': real2
        })
        
        print(f"[{v:2d}V] PSU={vout:>6s}V  M1: pin={pin1:5d}mV real={real1:7.3f}V  M2: pin={pin2:5d}mV real={real2:7.3f}V")
    
    # Turn off output
    send_psu(psu, 'OUT0')
    print("\nPSU output OFF. Calibration sweep complete.")
    
    psu.close()
    mcu.close()
    
    return results

def generate_lut_code(results):
    lut1 = [r['m1_pin_mv'] for r in results]
    lut2 = [r['m2_pin_mv'] for r in results]
    
    print("\n=== LUT for Module 1 (PA0, high-voltage side) ===")
    print("static const uint16_t voltage1_lut_mv[VOLTAGE_LUT_POINTS] =")
    print("{")
    for i in range(0, 61, 10):
        line = "  " + ", ".join(f"{lut1[j]}U" for j in range(i, min(i+10, 61)))
        if i + 10 < 61:
            line += ","
        print(line)
    print("};")
    
    print("\n=== LUT for Module 2 (PA2, low-voltage side) ===")
    print("static const uint16_t voltage2_lut_mv[VOLTAGE_LUT_POINTS] =")
    print("{")
    for i in range(0, 61, 10):
        line = "  " + ", ".join(f"{lut2[j]}U" for j in range(i, min(i+10, 61)))
        if i + 10 < 61:
            line += ","
        print(line)
    print("};")
    
    return lut1, lut2

def save_csv(results, filepath):
    with open(filepath, 'w', newline='') as f:
        writer = csv.writer(f)
        writer.writerow(['Target_V', 'PSU_Vout_V', 'M1_Pin_mV', 'M1_Real_V', 'M2_Pin_mV', 'M2_Real_V', 'M1_Error_V', 'M2_Error_V'])
        for r in results:
            m1_err = r['m1_real_v'] - r['target_v'] if r['m1_real_v'] >= 0 else -1
            m2_err = r['m2_real_v'] - r['target_v'] if r['m2_real_v'] >= 0 else -1
            writer.writerow([r['target_v'], r['psu_vout'], r['m1_pin_mv'], r['m1_real_v'], r['m2_pin_mv'], r['m2_real_v'], f"{m1_err:.3f}", f"{m2_err:.3f}"])
    print(f"\nCalibration data saved to: {filepath}")

def main():
    results = run_calibration()
    lut1, lut2 = generate_lut_code(results)
    
    # Save CSV
    csv_path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'calibration_data.csv')
    save_csv(results, csv_path)
    
    # Print summary
    print("\n=== Summary ===")
    print(f"Points collected: {len(results)}")
    print(f"M1 pin range: {lut1[0]}mV - {lut1[-1]}mV")
    print(f"M2 pin range: {lut2[0]}mV - {lut2[-1]}mV")
    
    # Check linearity
    m1_max_err = max(abs(r['m1_real_v'] - r['target_v']) for r in results if r['m1_real_v'] >= 0)
    m2_max_err = max(abs(r['m2_real_v'] - r['target_v']) for r in results if r['m2_real_v'] >= 0)
    print(f"M1 max error (before recal): {m1_max_err:.3f}V")
    print(f"M2 max error (before recal): {m2_max_err:.3f}V")

if __name__ == "__main__":
    main()
