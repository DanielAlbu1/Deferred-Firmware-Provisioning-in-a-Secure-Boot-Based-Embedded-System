#!/usr/bin/env python3
"""
ota_server.py - Secure OTA Firmware Update Server
=================================================

Sends a signed MCUboot firmware image to the NUCLEO-H7S3L8 board
over TCP/Ethernet.

Protocol:
  1. Connect to device TCP port 5000
  2. Send 4-byte little-endian image size
  3. Send the signed image binary
  4. Wait for "OK\n" or "FAIL\n" response

Usage:
  python ota_server.py <device_ip> <firmware.bin> [--port 5000]

The firmware.bin must be a pre-signed MCUboot image. Use the
STM32CubeIDE/mcuboot signing tools to produce it:

  imgtool sign --key auth_key.pem --header-size 0x400 \
    --slot-size 0x20000 --version 1.0.0 --align 16 \
    firmware_raw.bin firmware_signed.bin

Security Notes:
  - The private signing key (auth_key.pem) never leaves this server
  - Only the public key is on the device (provisioned during factory setup)
  - The firmware is signed but NOT encrypted during transfer
  - Encryption at rest is handled by MCE on the device (TRNG-generated key)
  - OEMuROT bootloader verifies the signature before installing
"""

import argparse
import os
import socket
import struct
import sys
import time


def send_firmware(ip: str, port: int, firmware_path: str) -> bool:
    """
    Send a signed firmware binary to the device via TCP.

    Args:
        ip: Device IP address
        port: OTA server port (default 5000)
        firmware_path: Path to the signed firmware binary

    Returns:
        True if update was successful, False otherwise
    """
    # Read firmware file
    if not os.path.isfile(firmware_path):
        print(f"[ERROR] Firmware file not found: {firmware_path}")
        return False

    with open(firmware_path, "rb") as f:
        firmware_data = f.read()

    image_size = len(firmware_data)
    print(f"[INFO]  Firmware: {firmware_path}")
    print(f"[INFO]  Size: {image_size} bytes ({image_size / 1024:.1f} KB)")

    # Validate size
    max_slot_size = 128 * 1024  # 128 KB secondary slot
    if image_size > max_slot_size:
        print(f"[ERROR] Firmware too large ({image_size} > {max_slot_size} bytes)")
        return False

    if image_size == 0:
        print("[ERROR] Firmware file is empty")
        return False

    # Connect to device
    print(f"[INFO]  Connecting to {ip}:{port}...")
    try:
        sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        sock.settimeout(30)
        sock.connect((ip, port))
    except (socket.timeout, ConnectionRefusedError, OSError) as e:
        print(f"[ERROR] Connection failed: {e}")
        return False

    print("[INFO]  Connected!")

    try:
        # Step 1: Send 4-byte image size (little-endian)
        size_header = struct.pack("<I", image_size)
        sock.sendall(size_header)
        print(f"[INFO]  Sent image size: {image_size}")

        # Step 2: Send firmware data in chunks
        chunk_size = 4096
        bytes_sent = 0
        start_time = time.time()

        while bytes_sent < image_size:
            end = min(bytes_sent + chunk_size, image_size)
            chunk = firmware_data[bytes_sent:end]
            sock.sendall(chunk)
            bytes_sent += len(chunk)

            # Progress
            pct = bytes_sent * 100 // image_size
            elapsed = time.time() - start_time
            speed = bytes_sent / elapsed if elapsed > 0 else 0
            print(
                f"\r[SEND]  {bytes_sent}/{image_size} bytes "
                f"({pct}%) - {speed/1024:.1f} KB/s",
                end="",
            )

        elapsed = time.time() - start_time
        print(f"\n[INFO]  Transfer complete in {elapsed:.1f}s")

        # Step 3: Wait for device response
        print("[INFO]  Waiting for device response...")
        sock.settimeout(60)  # Longer timeout for flash write
        response = b""
        try:
            while True:
                data = sock.recv(1024)
                if not data:
                    break
                response += data
                if b"\n" in response:
                    break
        except socket.timeout:
            pass

        response_str = response.decode("utf-8", errors="replace").strip()
        if response_str.startswith("OK"):
            print(f"[OK]    Firmware update successful! Response: {response_str}")
            print("[INFO]  Device will reboot and install the update.")
            return True
        elif response_str.startswith("FAIL"):
            print(f"[FAIL]  Device rejected the firmware: {response_str}")
            return False
        else:
            print(f"[WARN]  Unexpected response: '{response_str}'")
            if not response_str:
                print("[INFO]  No response - device may have rebooted already.")
                return True
            return False

    except (socket.timeout, BrokenPipeError, ConnectionResetError) as e:
        print(f"\n[ERROR] Transfer error: {e}")
        return False

    finally:
        sock.close()


def main():
    parser = argparse.ArgumentParser(
        description="Secure OTA Firmware Update Server for NUCLEO-H7S3L8",
        epilog=(
            "Example:\n"
            "  python ota_server.py 192.168.0.10 firmware_signed.bin\n"
            "  python ota_server.py 192.168.0.10 firmware_signed.bin --port 5000"
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument("device_ip", help="IP address of the target device")
    parser.add_argument("firmware", help="Path to signed firmware binary (.bin)")
    parser.add_argument(
        "--port", type=int, default=5000, help="OTA TCP port (default: 5000)"
    )
    args = parser.parse_args()

    print("=" * 50)
    print("  Secure Supply Chain Boot - OTA Update Server")
    print("  Dissertation Project")
    print("=" * 50)
    print()

    success = send_firmware(args.device_ip, args.port, args.firmware)
    sys.exit(0 if success else 1)


if __name__ == "__main__":
    main()
