#!/usr/bin/env python3
"""
OTA Timing Measurement Script
Captures UART output from COM3 while sending OTA firmware.
Timestamps each received line for timing analysis.
"""

import serial
import threading
import time
import sys
import socket
import struct
import os

SERIAL_PORT = 'COM3'
BAUD_RATE = 115200
BOARD_IP = '192.168.1.102'
OTA_PORT = 5000
FW_FILE = os.path.join(os.path.dirname(__file__), '..', 'Binary', 'SecureOTA_App_signed.bin')

uart_lines = []
stop_event = threading.Event()

def uart_reader():
    """Read UART lines and timestamp them."""
    try:
        ser = serial.Serial(SERIAL_PORT, BAUD_RATE, timeout=1)
        print(f"[HOST] Serial port {SERIAL_PORT} opened at {BAUD_RATE} baud")
        ser.reset_input_buffer()
        
        while not stop_event.is_set():
            line = ser.readline()
            if line:
                ts = time.time()
                text = line.decode('ascii', errors='replace').rstrip('\r\n')
                uart_lines.append((ts, text))
                print(f"[{ts:.3f}] {text}")
    except serial.SerialException as e:
        print(f"[HOST] Serial error: {e}")
    finally:
        if 'ser' in locals():
            ser.close()

def send_ota_firmware():
    """Connect to board and send the OTA firmware."""
    fw_path = os.path.abspath(FW_FILE)
    print(f"[HOST] Loading firmware: {fw_path}")
    
    with open(fw_path, 'rb') as f:
        fw_data = f.read()
    
    print(f"[HOST] Firmware size: {len(fw_data)} bytes")
    print(f"[HOST] Connecting to {BOARD_IP}:{OTA_PORT}...")
    
    sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    sock.settimeout(30)
    
    try:
        sock.connect((BOARD_IP, OTA_PORT))
        print(f"[HOST] Connected. Sending size header...")
        
        # Send 4-byte size (little-endian)
        sock.sendall(struct.pack('<I', len(fw_data)))
        time.sleep(0.1)
        
        # Send firmware in chunks
        CHUNK_SIZE = 4096
        sent = 0
        t_start = time.time()
        
        while sent < len(fw_data):
            end = min(sent + CHUNK_SIZE, len(fw_data))
            sock.sendall(fw_data[sent:end])
            sent = end
        
        t_end = time.time()
        print(f"[HOST] Sent {sent} bytes in {t_end - t_start:.3f}s "
              f"({sent / (t_end - t_start) / 1024:.1f} KB/s)")
        
        # Wait for response
        sock.settimeout(120)
        response = sock.recv(256)
        print(f"[HOST] Response: {response.decode('ascii', errors='replace').strip()}")
        
    except Exception as e:
        print(f"[HOST] Error: {e}")
    finally:
        sock.close()

def parse_timing_results():
    """Parse TIMING lines and compute durations."""
    print("\n" + "="*70)
    print("OTA TIMING ANALYSIS")
    print("="*70)
    
    timings = {}
    for ts, text in uart_lines:
        if '[TIMING]' in text:
            # Extract key=value
            parts = text.split('[TIMING]')[1].strip()
            if '=' in parts:
                key, val = parts.split('=', 1)
                try:
                    timings[key.strip()] = int(val.strip())
                except ValueError:
                    pass
            print(f"  {parts}  (host_ts={ts:.3f})")
    
    print("\n--- MCU Tick Deltas (ms) ---")
    
    pairs = [
        ("Network Transfer",        "connect_tick",         "transfer_done_tick"),
        ("SHA-256 (HW)",            "sha256_start_tick",    "sha256_done_tick"),
        ("ECDSA-P256 Verify",       "ecdsa_start_tick",     "ecdsa_done_tick"),
        ("Total Crypto Verify",     "sha256_start_tick",    "ecdsa_done_tick"),
        ("Sec Slot Erase",          "sec_erase_start_tick", "sec_flash_erase_done_tick"),
        ("Sec Slot Write",          "sec_flash_erase_done_tick", "flash_write_done_tick"),
        ("Total Flash Write",       "verify_done_tick",     "flash_write_done_tick"),
        ("Install: Read Secondary", "install_start_tick",   "sec_read_done_tick"),
        ("Install: Erase Primary",  "sec_read_done_tick",   "pri_erase_done_tick"),
        ("Install: Write Primary",  "pri_erase_done_tick",  "pri_write_done_tick"),
        ("Install: Verify Primary", "pri_write_done_tick",  "pri_verify_done_tick"),
        ("Install: Erase Secondary","pri_verify_done_tick", "sec_erase_done_tick"),
        ("Total Install",           "install_start_tick",   "install_complete_tick"),
        ("Total OTA (excl reboot)", "connect_tick",         "install_complete_tick"),
    ]
    
    for label, start, end in pairs:
        if start in timings and end in timings:
            delta = timings[end] - timings[start]
            print(f"  {label:30s} : {delta:6d} ms  ({delta/1000:.2f} s)")
        else:
            missing = []
            if start not in timings: missing.append(start)
            if end not in timings: missing.append(end)
            print(f"  {label:30s} : MISSING ({', '.join(missing)})")
    
    # Summary table for dissertation
    print("\n" + "="*70)
    print("DISSERTATION TABLE (Romanian)")
    print("="*70)
    
    table_rows = [
        ("Transfer rețea (TCP)",     "connect_tick",         "transfer_done_tick"),
        ("Verificare hash SHA-256",  "sha256_start_tick",    "sha256_done_tick"),
        ("Verificare semnătură ECDSA-P256", "ecdsa_start_tick", "ecdsa_done_tick"),
        ("Scriere slot secundar",    "verify_done_tick",     "flash_write_done_tick"),
        ("Instalare (sec→pri copy)", "install_start_tick",   "install_complete_tick"),
        ("Ciclu OTA complet",        "connect_tick",         "install_complete_tick"),
    ]
    
    print(f"{'Etapa OTA':<40s} | {'Timp (ms)':>10s} | {'Timp (s)':>8s}")
    print("-"*65)
    for label, start, end in table_rows:
        if start in timings and end in timings:
            delta = timings[end] - timings[start]
            print(f"{label:<40s} | {delta:>10d} | {delta/1000:>8.2f}")
        else:
            print(f"{label:<40s} | {'N/A':>10s} | {'N/A':>8s}")
    
    # Additional metrics
    if "connect_tick" in timings and "transfer_done_tick" in timings:
        transfer_ms = timings["transfer_done_tick"] - timings["connect_tick"]
        if transfer_ms > 0:
            throughput = 131072 / (transfer_ms / 1000) / 1024
            print(f"\nDebit transfer rețea: {throughput:.1f} KB/s")
    
    if "verify_done_tick" in timings and "flash_write_done_tick" in timings:
        write_ms = timings["flash_write_done_tick"] - timings["verify_done_tick"]
        if write_ms > 0:
            flash_speed = 131072 / (write_ms / 1000) / 1024
            print(f"Debit scriere flash (SPI 1-1-1): {flash_speed:.1f} KB/s")

def main():
    print("="*70)
    print("OTA Timing Measurement - Dissertation Project")
    print("="*70)
    
    # Start UART reader thread
    reader_thread = threading.Thread(target=uart_reader, daemon=True)
    reader_thread.start()
    
    # Wait a bit for UART to settle and capture boot messages
    print("[HOST] Waiting 3s for board to boot...")
    time.sleep(3)
    
    # Send OTA firmware
    send_ota_firmware()
    
    # Wait for install process to complete (install + reboot)
    print("[HOST] Waiting 60s for install and reboot...")
    time.sleep(60)
    
    # Stop UART reader
    stop_event.set()
    reader_thread.join(timeout=3)
    
    # Parse results
    parse_timing_results()
    
    # Save raw data
    raw_file = os.path.join(os.path.dirname(__file__), 'ota_timing_raw.txt')
    with open(raw_file, 'w') as f:
        for ts, text in uart_lines:
            f.write(f"{ts:.6f}\t{text}\n")
    print(f"\nRaw data saved to: {raw_file}")

if __name__ == '__main__':
    main()
