"""
Secure Provisioning Demo — Full Supply Chain Simulation
========================================================
Demonstrates the complete OEMiROT provisioning pipeline:
  1. HSM key initialization
  2. Firmware signing (plaintext — for OPEN state)
  3. Firmware encryption + signing (production demo)
  4. OBKey generation simulation
  5. Flash programming (actual, using plaintext image)
  6. Comparison: signed vs encrypted images

This script does NOT change the product state.
It uses the real STM32CubeProgrammer for flashing but only
deploys the plaintext signed image (compatible with OPEN state).

Usage:
    python provisioning_demo.py [--flash]    # --flash to actually program the board
    python provisioning_demo.py --demo-only  # just generate images, no flashing
"""

import sys
import os
import subprocess
import hashlib
import json
import struct
from datetime import datetime, timezone

# Add project paths
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
BINARY_DIR = os.path.join(SCRIPT_DIR, '..', 'Binary')
BINARY_DIR = os.path.normpath(BINARY_DIR)

sys.path.insert(0, SCRIPT_DIR)
from hsm_simulator import HSMSimulator

# STM32CubeProgrammer
PROGRAMMER = r'C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe'
EXT_LOADER = r'C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\ExternalLoader\MX25UW25645G_NUCLEO-H7S3L8-XSPIM1-OBL.stldr'

# Flash addresses
PRIMARY_SLOT = 0x90000000
SECONDARY_SLOT = 0x90020000

# OBK paths
ROT_PROV_DIR = os.path.normpath(os.path.join(
    SCRIPT_DIR, '..', '..', '..', '..', 'ROT_Provisioning', 'OEMiROT'))
OBK_DIR = os.path.join(ROT_PROV_DIR, 'Binary')


def banner(text):
    print()
    print("=" * 64)
    print(f"  {text}")
    print("=" * 64)


def step(num, text):
    print(f"\n{'─' * 64}")
    print(f"  Step {num}: {text}")
    print(f"{'─' * 64}")


def hex_dump(data, offset=0, count=64):
    """Print hex dump of first `count` bytes."""
    for i in range(0, min(count, len(data)), 16):
        hex_part = ' '.join(f'{b:02X}' for b in data[i:i+16])
        ascii_part = ''.join(chr(b) if 32 <= b < 127 else '.' for b in data[i:i+16])
        print(f"  {offset+i:08X}  {hex_part:<48s}  {ascii_part}")


def parse_mcuboot_header(data):
    """Parse MCUboot image header and print fields."""
    if len(data) < 32:
        return
    magic = struct.unpack_from('<I', data, 0)[0]
    load_addr = struct.unpack_from('<I', data, 4)[0]
    hdr_size = struct.unpack_from('<H', data, 8)[0]
    ptlv_size = struct.unpack_from('<H', data, 10)[0]
    img_size = struct.unpack_from('<I', data, 12)[0]
    flags = struct.unpack_from('<I', data, 16)[0]
    ver_major = data[20]
    ver_minor = data[21]
    ver_rev = struct.unpack_from('<H', data, 22)[0]

    print(f"  Magic:       0x{magic:08X} {'✓' if magic == 0x96f3b83d else '✗'}")
    print(f"  Header size: 0x{hdr_size:04X} ({hdr_size} bytes)")
    print(f"  Image size:  0x{img_size:08X} ({img_size} bytes)")
    print(f"  Flags:       0x{flags:08X} {'(ENCRYPTED)' if flags & 0x04 else '(PLAINTEXT)'}")
    print(f"  Version:     {ver_major}.{ver_minor}.{ver_rev}")
    return flags


def compare_images(path_signed, path_encrypted):
    """Compare signed vs encrypted images to show differences."""
    if not os.path.exists(path_signed) or not os.path.exists(path_encrypted):
        print("  Cannot compare — one or both images missing")
        return

    data_s = open(path_signed, 'rb').read()
    data_e = open(path_encrypted, 'rb').read()

    print(f"\n  {'Aspect':<30s} {'Plaintext Signed':<20s} {'Encrypted+Signed':<20s}")
    print(f"  {'─'*30} {'─'*20} {'─'*20}")
    print(f"  {'File size':<30s} {len(data_s):<20d} {len(data_e):<20d}")
    print(f"  {'SHA-256 (first 16 hex)':<30s} "
          f"{hashlib.sha256(data_s).hexdigest()[:16]:<20s} "
          f"{hashlib.sha256(data_e).hexdigest()[:16]:<20s}")

    # Parse headers
    flags_s = struct.unpack_from('<I', data_s, 16)[0] if len(data_s) > 20 else 0
    flags_e = struct.unpack_from('<I', data_e, 16)[0] if len(data_e) > 20 else 0
    print(f"  {'Header flags':<30s} 0x{flags_s:08X}{' (plain)':<12s} 0x{flags_e:08X}{' (enc)' if flags_e & 0x04 else '':<12s}")

    # Compare payload (after header)
    hdr = 0x400
    if len(data_s) > hdr + 16 and len(data_e) > hdr + 16:
        identical = data_s[hdr:hdr+16] == data_e[hdr:hdr+16]
        print(f"  {'Payload @0x400 (first 16B)':<30s} {'identical' if identical else 'DIFFERENT':<20s}")
        if not identical:
            print(f"\n  Plaintext payload start:")
            hex_dump(data_s[hdr:hdr+32], hdr, 32)
            print(f"\n  Encrypted payload start:")
            hex_dump(data_e[hdr:hdr+32], hdr, 32)


def simulate_obk_provisioning():
    """Show OBKey files that would be provisioned."""
    print("\n  OBKey files in provisioning infrastructure:")
    obk_files = [
        ('OEMiROT_Config.obk', 'Authentication + Encryption key hashes'),
        ('OEMiROT_Data.obk', 'Runtime configuration (encrypted with AHK)'),
        ('OEMiROT_Data_OPEN.obk', 'Runtime configuration (OPEN state, no AHK)'),
        ('OEMiROT_AHK_OPEN.obk', 'Dummy AHK for OPEN state'),
    ]

    for filename, description in obk_files:
        path = os.path.join(OBK_DIR, filename)
        exists = os.path.exists(path)
        size = os.path.getsize(path) if exists else 0
        status = f"{size:>6d} bytes" if exists else "  NOT FOUND"
        print(f"    {'✓' if exists else '✗'} {filename:<30s} {status:<15s}  {description}")

    print("\n  Provisioning commands (simulated — NOT executed):")
    print(f"    STM32_Programmer_CLI -c port=SWD -sdp OEMiROT_AHK_OPEN.obk")
    print(f"    STM32_Programmer_CLI -c port=SWD -sdp OEMiROT_Config.obk")
    print(f"    STM32_Programmer_CLI -c port=SWD -sdp OEMiROT_Data_OPEN.obk")
    print(f"\n  ⚠ In production (CLOSED state), OEMiROT_Data.obk would be used")
    print(f"    instead of OEMiROT_Data_OPEN.obk (data encrypted with AHK)")


def flash_image(image_path, address, do_flash=False):
    """Flash image to external flash (or simulate)."""
    if not do_flash:
        print(f"\n  [SIMULATE] Would flash: {os.path.basename(image_path)}")
        print(f"             Address: 0x{address:08X}")
        print(f"             Size: {os.path.getsize(image_path)} bytes")
        print(f"             Command: STM32_Programmer_CLI -c port=SWD mode=UR \\")
        print(f"                      -el MX25UW25645G_NUCLEO-H7S3L8-XSPIM1-OBL.stldr \\")
        print(f"                      -d {os.path.basename(image_path)} 0x{address:08X} -v")
        return True

    if not os.path.exists(PROGRAMMER):
        print(f"  ERROR: STM32_Programmer_CLI not found at {PROGRAMMER}")
        return False

    cmd = [
        PROGRAMMER,
        '-c', 'port=SWD', 'mode=UR',
        '-el', EXT_LOADER,
        '-d', image_path, f'0x{address:08X}', '-v'
    ]
    print(f"  Executing: {' '.join(os.path.basename(c) for c in cmd[:7])}...")
    result = subprocess.run(cmd, capture_output=True, text=True, timeout=60)
    if result.returncode == 0:
        print("  ✓ Flash programming successful")
        return True
    else:
        print(f"  ✗ Flash programming failed (exit code {result.returncode})")
        print(f"    {result.stderr[:200] if result.stderr else result.stdout[:200]}")
        return False


def main():
    do_flash = '--flash' in sys.argv
    demo_only = '--demo-only' in sys.argv or not do_flash

    banner("Secure Supply Chain — Provisioning Demo")
    print(f"  Date:     {datetime.now().strftime('%Y-%m-%d %H:%M:%S')}")
    print(f"  Mode:     {'DEMO ONLY (no flashing)' if demo_only else 'FULL (with flashing)'}")
    print(f"  Board:    NUCLEO-H7S3L8 (STM32H7S3L8HxH)")
    print(f"  State:    OPEN (0x39) — no product state change")

    # ── Step 1: HSM Initialization ──
    step(1, "HSM Initialization — Load Cryptographic Keys")
    hsm = HSMSimulator()
    hsm.initialize()

    # ── Step 2: Input Firmware ──
    step(2, "Input Firmware Verification")
    input_bin = os.path.join(BINARY_DIR, 'SecureOTA_App.bin')
    if not os.path.exists(input_bin):
        print(f"  ERROR: {input_bin} not found. Build the project first.")
        sys.exit(1)

    input_data = open(input_bin, 'rb').read()
    input_hash = hashlib.sha256(input_data).hexdigest()
    print(f"  Input:    {os.path.basename(input_bin)}")
    print(f"  Size:     {len(input_data)} bytes")
    print(f"  SHA-256:  {input_hash}")
    print(f"\n  First 32 bytes (raw firmware):")
    hex_dump(input_data, 0, 32)

    # ── Step 3: Sign Firmware (Plaintext) ──
    step(3, "HSM Operation — Sign Firmware (Plaintext, for OPEN state)")
    output_signed = os.path.join(BINARY_DIR, 'SecureOTA_App_signed.bin')
    hsm.sign_firmware(input_bin, output_signed, version='1.2.0')

    data_signed = open(output_signed, 'rb').read()
    print(f"\n  MCUboot header (plaintext signed):")
    parse_mcuboot_header(data_signed)

    # ── Step 4: Encrypt + Sign Firmware ──
    step(4, "HSM Operation — Encrypt + Sign Firmware (Production Demo)")
    output_encrypted = os.path.join(BINARY_DIR, 'SecureOTA_App_enc_sign.bin')
    hsm.encrypt_and_sign_firmware(input_bin, output_encrypted, version='1.2.0')

    data_encrypted = open(output_encrypted, 'rb').read()
    print(f"\n  MCUboot header (encrypted + signed):")
    parse_mcuboot_header(data_encrypted)

    # ── Step 5: Compare Images ──
    step(5, "Image Comparison — Plaintext vs Encrypted")
    compare_images(output_signed, output_encrypted)

    # ── Step 6: OBKey Provisioning (Simulated) ──
    step(6, "OBKey Provisioning (Simulated)")
    simulate_obk_provisioning()

    # ── Step 7: Flash Programming ──
    step(7, f"Flash Programming {'(LIVE)' if not demo_only else '(Simulated)'}")
    print(f"\n  In OPEN state, we flash the PLAINTEXT signed image.")
    print(f"  The encrypted image is generated for demonstration only.")
    print(f"  In CLOSED/LOCKED state, MCE would decrypt it at runtime.\n")
    flash_image(output_signed, PRIMARY_SLOT, do_flash=not demo_only)

    # ── Step 8: Audit Log ──
    step(8, "HSM Audit Log")
    audit_path = os.path.join(BINARY_DIR, 'hsm_audit_log.json')
    hsm.save_audit_log(audit_path)

    log = hsm.get_audit_log()
    print(f"\n  Audit log saved: {os.path.basename(audit_path)} ({len(log)} entries)")
    for entry in log:
        ts = entry['timestamp'][:19]
        print(f"    [{ts}] {entry['event']}: {entry['details'][:70]}")

    # ── Summary ──
    banner("Provisioning Demo Complete")
    print(f"  Generated files:")
    print(f"    ├── SecureOTA_App_signed.bin     ({os.path.getsize(output_signed):>7d} bytes)  ← flashed in OPEN state")
    print(f"    ├── SecureOTA_App_enc_sign.bin   ({os.path.getsize(output_encrypted):>7d} bytes)  ← production demo")
    print(f"    └── hsm_audit_log.json           ({os.path.getsize(audit_path):>7d} bytes)  ← audit trail")
    print()
    print(f"  Supply Chain Security Model:")
    print(f"    ✓ Firmware integrity:      ECDSA-P256 signature")
    print(f"    ✓ Firmware confidentiality: AES-CTR encryption (ECIES key wrap)")
    print(f"    ✓ Key management:           HSM simulator (keys never exported)")
    print(f"    ✓ Audit trail:              JSON log with timestamps")
    print(f"    ⚠ MCE decryption:           Requires CLOSED state (not available)")
    print(f"    ⚠ OBKey provisioning:       Simulated (real OBK files exist)")
    print()
    if demo_only:
        print(f"  To flash the board, run: python provisioning_demo.py --flash")
    print()


if __name__ == '__main__':
    main()
