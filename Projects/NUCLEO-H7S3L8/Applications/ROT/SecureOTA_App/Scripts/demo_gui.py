#!/usr/bin/env python3
"""GUI demo pentru provisioning securizat + OTA pe NUCLEO-H7S3L8.

Flux rapid:
1) Programare OBKeys + SecureOTA app (SWD/HotPlug)
2) Selectare firmware .bin + semnare cu cheia .pem
3) Trimitere OTA prin TCP
"""

import tkinter as tk
from tkinter import ttk, scrolledtext, filedialog
import threading
import serial
import socket
import struct
import subprocess
import time
import os
import sys
import re

# ============ CONFIGURATION ============
SERIAL_PORT = 'COM3'
BAUD_RATE = 115200
OTA_PORT = 5000

BASE_DIR = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.abspath(os.path.join(BASE_DIR, '..', '..', '..', '..'))  # NUCLEO-H7S3L8

PROGRAMMER_CLI = r"C:\ST\STM32CubeIDE_2.0.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.win32_2.2.300.202508131133\tools\bin\STM32_Programmer_CLI.exe"
EXT_LOADER = r"C:\ST\STM32CubeIDE_2.0.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.cubeprogrammer.win32_2.2.300.202508131133\tools\bin\ExternalLoader\MX25UW25645G_NUCLEO-H7S3L8-XSPIM1-OBL.stldr"

OBK_DIR = os.path.abspath(os.path.join(BASE_DIR, '..', '..', '..', '..', 'ROT_Provisioning', 'OEMiROT', 'Binary'))
SECUREOTA_SIGNED = os.path.abspath(os.path.join(BASE_DIR, '..', 'Binary', 'SecureOTA_App_signed.bin'))
BLINKY_DEFAULT = os.path.abspath(os.path.join(BASE_DIR, '..', '..', 'Blinky_App', 'Binary', 'Blinky_App.bin'))
SIGNING_KEY_DEFAULT = os.path.join(PROJECT_ROOT, 'ROT_Provisioning', 'OEMiROT', 'Keys', 'OEMiROT_Authentication.pem')


class DemoApp:
    def __init__(self, root):
        self.root = root
        self.root.title("Secure Deferred Provisioning - Live Demo")
        self.root.geometry("900x700")
        self.root.configure(bg='#1e1e2e')

        self.serial_port = None
        self.serial_thread = None
        self.serial_running = False
        self.board_ip = None

        self._build_ui()

    def _build_ui(self):
        # Title
        title_frame = tk.Frame(self.root, bg='#1e1e2e')
        title_frame.pack(fill='x', padx=10, pady=5)
        tk.Label(title_frame, text="Secure OTA Provisioning Demo",
                 font=('Segoe UI', 18, 'bold'), fg='#cdd6f4', bg='#1e1e2e').pack()
        tk.Label(title_frame, text="NUCLEO-H7S3L8 | STM32H7S3 @ 600 MHz | Ethernet OTA",
                 font=('Segoe UI', 10), fg='#6c7086', bg='#1e1e2e').pack()

        # Steps frame
        steps_frame = tk.Frame(self.root, bg='#1e1e2e')
        steps_frame.pack(fill='x', padx=10, pady=10)

        # Phase 1: Factory
        self.phase1_frame = self._create_phase(steps_frame,
            "① FABRICĂ: Programare inițială (mediu untrusted)",
            "Programează OBKeys (chei publice) + aplicația de provisioning în flash extern.\n"
            "După execuție: apasă NRST pe placă și așteaptă IP-ul în serial monitor.",
            "#f38ba8", self._do_factory_flash)

        # Phase 2: Visual separator (no button)
        sep_frame = tk.Frame(steps_frame, bg='#313244', bd=1, relief='raised')
        sep_frame.pack(fill='x', pady=3)
        sep_inner = tk.Frame(sep_frame, bg='#313244')
        sep_inner.pack(fill='x', padx=10, pady=8)
        tk.Label(sep_inner, text="⟶  TRANSPORT: Placa ajunge la client fără firmware operațional",
                 font=('Segoe UI', 10, 'italic'), fg='#fab387', bg='#313244').pack(anchor='w')
        tk.Label(sep_inner, text="    Doar agentul de provisioning rulează. Așteaptă pe Ethernet un firmware semnat.",
                 font=('Segoe UI', 9), fg='#bac2de', bg='#313244').pack(anchor='w')

        # Phase 3: OTA Deploy
        self.phase3_frame = self._create_phase(steps_frame,
            "② DEPLOYMENT: Trimite firmware semnat via OTA (mediu trusted)",
            "Selectează un binar (.bin), îl semnează cu cheia privată ECDSA-P256, trimite prin TCP.\n"
            "Placa verifică semnătura (SHA-256 + ECDSA) → instalează → reboot.",
            "#a6e3a1", self._do_ota_deploy)

        # File picker for custom binary
        picker_frame = tk.Frame(steps_frame, bg='#1e1e2e')
        picker_frame.pack(fill='x', padx=15, pady=(0, 2))
        tk.Label(picker_frame, text="Binar:", font=('Segoe UI', 9),
                 fg='#a6adc8', bg='#1e1e2e').pack(side='left')
        self.bin_entry = tk.Entry(picker_frame, width=60, font=('Consolas', 9),
                                  bg='#11111b', fg='#cdd6f4', insertbackground='#cdd6f4')
        self.bin_entry.pack(side='left', padx=5, fill='x', expand=True)
        self.bin_entry.insert(0, BLINKY_DEFAULT)
        ttk.Button(picker_frame, text="Browse...", command=self._browse_binary,
                   width=10).pack(side='left', padx=3)

        # Key picker for signing key
        key_frame = tk.Frame(steps_frame, bg='#1e1e2e')
        key_frame.pack(fill='x', padx=15, pady=(0, 5))
        tk.Label(key_frame, text="Cheie:", font=('Segoe UI', 9),
                 fg='#a6adc8', bg='#1e1e2e').pack(side='left')
        self.key_entry = tk.Entry(key_frame, width=60, font=('Consolas', 9),
                                  bg='#11111b', fg='#f9e2af', insertbackground='#f9e2af')
        self.key_entry.pack(side='left', padx=5, fill='x', expand=True)
        self.key_entry.insert(0, SIGNING_KEY_DEFAULT)
        ttk.Button(key_frame, text="Browse...", command=self._browse_key,
                   width=10).pack(side='left', padx=3)

        # Serial Monitor
        monitor_frame = tk.LabelFrame(self.root, text=" Serial Monitor ",
                                       font=('Segoe UI', 10, 'bold'),
                                       fg='#89b4fa', bg='#1e1e2e')
        monitor_frame.pack(fill='both', expand=True, padx=10, pady=5)

        self.serial_text = scrolledtext.ScrolledText(monitor_frame,
            font=('Consolas', 9), bg='#11111b', fg='#cdd6f4',
            insertbackground='#cdd6f4', wrap='word', height=15)
        self.serial_text.pack(fill='both', expand=True, padx=5, pady=5)

        # IP entry + COM port + Reset button
        bottom_frame = tk.Frame(self.root, bg='#313244')
        bottom_frame.pack(fill='x', side='bottom')

        # COM port selector
        tk.Label(bottom_frame, text="COM:", font=('Segoe UI', 9),
                 fg='#a6adc8', bg='#313244').pack(side='right', padx=(10,2))
        self.com_entry = tk.Entry(bottom_frame, width=6, font=('Consolas', 10),
                                  bg='#11111b', fg='#f9e2af', insertbackground='#f9e2af')
        self.com_entry.pack(side='right', padx=2, pady=2)
        self.com_entry.insert(0, SERIAL_PORT)

        # Separator
        tk.Label(bottom_frame, text="│", font=('Segoe UI', 9),
                 fg='#585b70', bg='#313244').pack(side='right', padx=3)

        # Manual IP entry (auto-filled by DHCP detection)
        tk.Label(bottom_frame, text="Board IP:", font=('Segoe UI', 9),
                 fg='#a6adc8', bg='#313244').pack(side='right', padx=(10,2))
        self.ip_entry = tk.Entry(bottom_frame, width=15, font=('Consolas', 10),
                                  bg='#11111b', fg='#a6e3a1', insertbackground='#a6e3a1')
        self.ip_entry.pack(side='right', padx=2, pady=2)
        self.ip_entry.insert(0, "192.168.1.108")
        self.ip_entry.bind('<Return>', lambda e: self._set_ip_from_entry())

        ttk.Button(bottom_frame, text="↺ Reset Board", command=self._do_reset,
                   width=14).pack(side='right', padx=5, pady=2)

        self.status_var = tk.StringVar(value="Pregătit - conectează placa prin SWD și pornește pasul 1")
        tk.Label(bottom_frame, textvariable=self.status_var,
                 font=('Segoe UI', 9), fg='#a6adc8', bg='#313244',
                 anchor='w', padx=10).pack(fill='x', side='left')

    def _entry_dir_or_cwd(self, entry_value):
        """Returnează folderul inițial pentru dialoguri (fallback = cwd)."""
        base = os.path.dirname(entry_value)
        return base if base and os.path.isdir(base) else os.getcwd()

    def _create_phase(self, parent, title, desc, color, command):
        frame = tk.Frame(parent, bg='#313244', bd=1, relief='raised')
        frame.pack(fill='x', pady=3)

        left = tk.Frame(frame, bg='#313244')
        left.pack(side='left', fill='x', expand=True, padx=10, pady=8)

        tk.Label(left, text=title, font=('Segoe UI', 11, 'bold'),
                fg=color, bg='#313244', anchor='w').pack(fill='x')
        tk.Label(left, text=desc, font=('Segoe UI', 9),
                fg='#bac2de', bg='#313244', anchor='w', justify='left').pack(fill='x')

        btn = ttk.Button(frame, text="▶ Execute", command=command, width=12)
        btn.pack(side='right', padx=10, pady=8)

        return frame

    def _log(self, msg, tag=None):
        self.serial_text.insert('end', msg + '\n', tag)
        self.serial_text.see('end')

    def _log_host(self, msg):
        self.root.after(0, lambda: self._log(f"[HOST] {msg}"))

    def _set_status(self, msg):
        self.root.after(0, lambda: self.status_var.set(msg))

    def _browse_binary(self):
        """Selectează firmware-ul .bin care va fi semnat și trimis OTA."""
        path = filedialog.askopenfilename(
            title="Selectează firmware binar",
            filetypes=[("Binary files", "*.bin"), ("All files", "*.*")],
            initialdir=self._entry_dir_or_cwd(self.bin_entry.get()))
        if path:
            self.bin_entry.delete(0, 'end')
            self.bin_entry.insert(0, path)

    def _browse_key(self):
        """Selectează cheia privată .pem folosită la semnare."""
        path = filedialog.askopenfilename(
            title="Selectează cheia privată de semnare",
            filetypes=[("PEM keys", "*.pem"), ("All files", "*.*")],
            initialdir=self._entry_dir_or_cwd(self.key_entry.get()))
        if path:
            self.key_entry.delete(0, 'end')
            self.key_entry.insert(0, path)

    def _sign_binary(self, input_bin):
        """Semnează un fișier .bin cu imgtool și returnează fișierul semnat."""
        # Import imgtool from mcuboot
        mcuboot_scripts = r'C:\DizertatieFW\STM32CubeH7RS\Middlewares\Third_Party\mcuboot\scripts'
        if mcuboot_scripts not in sys.path:
            sys.path.insert(0, mcuboot_scripts)
        from imgtool import image
        from imgtool.version import decode_version
        from imgtool.keys import load as load_key

        key_path = self.key_entry.get().strip()
        if not os.path.isfile(key_path):
            raise FileNotFoundError(f"Cheia nu există: {key_path}")
        key = load_key(key_path)

        # Output: same name with _signed suffix
        base, ext = os.path.splitext(input_bin)
        output_bin = base + '_signed' + ext

        img = image.Image(
            version=decode_version('2.0.0'),
            header_size=0x400,
            pad_header=True,
            pad=True,
            confirm=False,
            align=16,
            slot_size=0x20000,
            max_sectors=None,
            overwrite_only=True,
            endian='little',
            load_addr=None,
            rom_fixed=None,
            erased_val=None,
            save_enctlv=False,
            security_counter='auto',
            magic_val=0x96f3b83d,
            no_pad_tlv=False,
        )

        img.load(input_bin)
        img.create(key, 'hash', None, dependencies=None, sw_type=None,
                   custom_tlvs={}, clear=False, licence='0')
        img.save(output_bin, None)

        return output_bin, os.path.getsize(output_bin)

    def _set_ip_from_entry(self):
        """Preia IP-ul introdus manual."""
        self.board_ip = self.ip_entry.get().strip()
        self._log_host(f"IP setat manual: {self.board_ip}")

    def _update_ip(self, ip):
        """Actualizează IP-ul detectat pe UART."""
        self.board_ip = ip
        self.ip_entry.delete(0, 'end')
        self.ip_entry.insert(0, ip)

    # ======== RESET ========
    def _do_reset(self):
        """Refă pașii din fabricație pentru un demo repetabil."""
        threading.Thread(target=self._reset_worker, daemon=True).start()

    def _reset_worker(self):
        self._stop_serial()
        self.board_ip = None
        self._log_host("")
        self._log_host("[RESET] Reprovisionare OBKeys + flash SecureOTA_App...")
        self._provision_obkeys()
        self._flash_secureota()
        self._log_host("[RESET] Gata. Apasă NRST pe placă și așteaptă DHCP...")
        self._set_status("Reset complet - apasă NRST și așteaptă IP")
        self._start_serial()

    # ======== PHASE 1: Factory Flash ========
    def _do_factory_flash(self):
        threading.Thread(target=self._factory_flash_worker, daemon=True).start()

    def _provision_obkeys(self):
        """Programează OBKeys necesare pentru OEMiROT (ap=1 HotPlug)."""
        obk_files = ['OEMiROT_AHK_OPEN.obk', 'OEMiROT_Config.obk', 'OEMiROT_Data_OPEN.obk']
        for obk in obk_files:
            path = os.path.join(OBK_DIR, obk)
            if not os.path.isfile(path):
                self._log_host(f"  WARNING: {obk} not found, skipping")
                continue
            cmd = [PROGRAMMER_CLI, '-c', 'port=SWD', 'speed=fast', 'ap=1', 'mode=Hotplug',
                   '-sdp', path]
            result = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
            if 'successfully' in result.stdout.lower():
                self._log_host(f"  ✓ {obk} provisioned")
            else:
                self._log_host(f"  ✗ {obk} FAILED: {result.stdout[-100:]}")

    def _flash_secureota(self):
        """Scrie SecureOTA_App în external flash, păstrând OBKeys."""
        cmd = [
            PROGRAMMER_CLI,
            '-c', 'port=SWD', 'mode=HotPlug',
            '-el', EXT_LOADER,
            '-d', SECUREOTA_SIGNED, '0x90000000',
            '-v'
        ]
        result = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
        output = result.stdout + result.stderr
        if 'verified successfully' in output.lower():
            self._log_host("  ✓ SecureOTA_App flashed & verified")
        else:
            self._log_host(f"  ✗ Flash failed!")
            for line in output.splitlines():
                if 'error' in line.lower():
                    self._log_host(f"    {line.strip()}")

    def _factory_flash_worker(self):
        self._stop_serial()
        self.board_ip = None

        self._set_status("Pas 1: Provisionare OBKeys + flash firmware prin SWD...")
        self._log_host("=" * 60)
        self._log_host("PHASE 1: FACTORY PROVISIONING")
        self._log_host("=" * 60)

        # Check that signed image exists
        if not os.path.isfile(SECUREOTA_SIGNED):
            self._log_host(f"ERROR: {SECUREOTA_SIGNED} not found!")
            self._set_status("Eroare: imaginea de provisioning nu a fost găsită")
            return

        self._log_host(f"Image: SecureOTA_App_signed.bin ({os.path.getsize(SECUREOTA_SIGNED)} bytes)")

        # Step 1: Provision OBKeys
        self._log_host("")
        self._log_host("Step 1: Programming OBKeys (authentication keys + config)...")
        self._provision_obkeys()

        # Step 2: Flash application to external flash
        self._log_host("")
        self._log_host("Step 2: Flashing provisioning app to external flash...")
        self._flash_secureota()

        self._log_host("")
        self._log_host("✓ Factory provisioning complete!")
        self._log_host("  Board needs power cycle to activate OBKeys.")
        self._log_host("  >> Press NRST button or unplug/replug USB <<")
        self._log_host("")
        self._set_status("Pas 1 gata - apasă NRST și urmărește IP-ul în serial monitor")

        # Start serial monitor to capture boot messages
        self._start_serial()

    # ======== PHASE 3: OTA Deploy ========
    def _do_ota_deploy(self):
        threading.Thread(target=self._ota_deploy_worker, daemon=True).start()

    def _ota_deploy_worker(self):
        self._set_status("② Deployment: Semnare + trimitere firmware...")
        self._log_host("")
        self._log_host("=" * 60)
        self._log_host("② DEPLOYMENT: SECURE OTA")
        self._log_host("=" * 60)

        # Get selected binary
        input_bin = self.bin_entry.get().strip()
        if not input_bin or not os.path.isfile(input_bin):
            self._log_host(f"ERROR: Fișierul nu există: {input_bin}")
            self._set_status("Eroare: Selectează un fișier .bin valid")
            return

        bin_name = os.path.basename(input_bin)
        self._log_host(f"  Binar selectat: {bin_name} ({os.path.getsize(input_bin)} bytes)")

        # Step 1: Sign the binary
        self._log_host("")
        self._log_host("Step 1: Semnare firmware cu cheia privată ECDSA-P256...")
        try:
            signed_path, signed_size = self._sign_binary(input_bin)
            signed_name = os.path.basename(signed_path)
            self._log_host(f"  ✓ Semnat: {signed_name} ({signed_size} bytes, MCUboot header + ECDSA sig)")
        except Exception as e:
            self._log_host(f"ERROR: Semnarea a eșuat: {e}")
            self._set_status("Eroare la semnare")
            return

        # Step 2: Send over TCP
        self._log_host("")
        ip = self.ip_entry.get().strip()
        if not ip:
            self._log_host("ERROR: Nu am IP! Introdu IP-ul plăcii sau apasă NRST pentru auto-detect.")
            self._set_status("Eroare: Introdu IP-ul plăcii")
            return
        self.board_ip = ip
        self._log_host(f"Step 2: Trimitere {signed_name} → {ip}:{OTA_PORT} via TCP...")

        try:
            with open(signed_path, 'rb') as f:
                fw_data = f.read()

            sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
            sock.settimeout(30)
            sock.connect((ip, OTA_PORT))
            self._log_host(f"  Conectat la placă. Trimit {len(fw_data)} bytes...")

            # Send size header (4 bytes LE)
            sock.sendall(struct.pack('<I', len(fw_data)))
            time.sleep(0.1)

            # Send firmware
            t_start = time.time()
            sock.sendall(fw_data)
            t_send = time.time() - t_start
            self._log_host(f"  Trimis în {t_send:.2f}s ({len(fw_data)/t_send/1024:.0f} KB/s)")

            # Wait for response
            sock.settimeout(120)
            response = sock.recv(256).decode('ascii', errors='replace').strip()
            self._log_host(f"  Răspuns placă: {response}")
            sock.close()

            if response.startswith('OK'):
                self._log_host("")
                self._log_host("✓ Firmware acceptat! Placa instalează și rebootează...")
                self._log_host("  (Urmărește serial monitor pentru confirmare)")
            else:
                self._log_host(f"✗ Firmware RESPINS: {response}")
                self._set_status("② Firmware respins de placă")
                return

        except Exception as e:
            self._log_host(f"ERROR: {e}")
            self._set_status(f"Eroare: {e}")
            return

        # Wait for reboot and new firmware messages
        time.sleep(8)
        self._log_host("")
        self._log_host("=" * 60)
        self._log_host("✓ DEMO COMPLET!")
        self._log_host(f"  Firmware-ul {bin_name} rulează pe placă.")
        self._log_host("  Lanț de încredere: Semnat → Verificat → Instalat → Boot")
        self._log_host("=" * 60)
        self._set_status(f"Demo complet — {bin_name} rulează pe placă!")

    # ======== Serial Monitor ========
    def _start_serial(self):
        if self.serial_running:
            return
        self.serial_running = True
        self.serial_thread = threading.Thread(target=self._serial_reader, daemon=True)
        self.serial_thread.start()

    def _stop_serial(self):
        self.serial_running = False
        if self.serial_port and self.serial_port.is_open:
            try:
                self.serial_port.close()
            except Exception:
                pass
        self.serial_port = None
        time.sleep(0.3)

    def _serial_reader(self):
        try:
            self.serial_port = serial.Serial(self.com_entry.get().strip(), BAUD_RATE, timeout=0.5)
            self.serial_port.reset_input_buffer()
            while self.serial_running:
                line = self.serial_port.readline()
                if line:
                    text = line.decode('ascii', errors='replace').rstrip('\r\n')
                    self.root.after(0, lambda t=text: self._log(t))
                    # Auto-detect board IP from DHCP message
                    m = re.search(r'DHCP assigned IP:\s*(\d+\.\d+\.\d+\.\d+)', text)
                    if m:
                        ip = m.group(1)
                        self.root.after(0, lambda ip=ip: self._update_ip(ip))
                        self.root.after(0, lambda: self._set_status(
                            f"Placa este online la {self.board_ip} - gata pentru pasul 2"))
        except serial.SerialException as e:
            self.root.after(0, lambda: self._log(f"[SERIAL] Error: {e}"))
        finally:
            if self.serial_port and self.serial_port.is_open:
                self.serial_port.close()

    def on_close(self):
        self.serial_running = False
        if self.serial_port and self.serial_port.is_open:
            self.serial_port.close()
        self.root.destroy()


def main():
    root = tk.Tk()
    app = DemoApp(root)
    root.protocol("WM_DELETE_WINDOW", app.on_close)
    root.mainloop()


if __name__ == '__main__':
    main()
