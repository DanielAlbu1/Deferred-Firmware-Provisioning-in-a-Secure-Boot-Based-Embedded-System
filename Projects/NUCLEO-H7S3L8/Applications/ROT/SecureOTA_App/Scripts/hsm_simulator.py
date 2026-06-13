"""
HSM (Hardware Security Module) Simulator for Secure Supply Chain
================================================================
Simulates an HSM card that stores cryptographic keys and performs
firmware signing + encryption operations. In a production environment,
the private keys never leave the HSM — this module encapsulates that
model by exposing only high-level operations.

Usage:
    from hsm_simulator import HSMSimulator
    hsm = HSMSimulator(keys_dir)
    hsm.sign_and_encrypt_firmware(input_bin, output_signed, output_encrypted)

Architecture:
    ┌─────────────────────────────────────────────┐
    │              HSM Simulator                   │
    │                                              │
    │  ┌──────────────────┐  ┌──────────────────┐  │
    │  │  Signing Key     │  │  Encryption Key  │  │
    │  │  (ECDSA-P256)    │  │  (ECDSA-P256)    │  │
    │  │  PRIVATE — never │  │  PUBLIC — used   │  │
    │  │  exported        │  │  for ECIES wrap  │  │
    │  └──────────────────┘  └──────────────────┘  │
    │                                              │
    │  Operations:                                 │
    │    sign()           → ECDSA signature        │
    │    encrypt()        → AES-CTR + ECIES wrap   │
    │    sign_and_encrypt() → both in one pass     │
    └─────────────────────────────────────────────┘

Note: In our OPEN-state implementation, the encrypted image cannot be
decrypted by the MCE (requires CLOSED state + SAES/AHK). The plaintext
signed image is used for actual flashing. Both images are generated to
demonstrate the full secure supply chain pipeline.
"""

import sys
import os
import hashlib
import json
from datetime import datetime, timezone

# Add imgtool to path
sys.path.insert(0, r'C:\DizertatieFW\STM32CubeH7RS\Middlewares\Third_Party\mcuboot\scripts\imgtool')
from imgtool import image
from imgtool.version import decode_version
from imgtool.keys import load as load_key


class HSMSimulator:
    """Simulates an HSM that holds signing and encryption keys."""

    # Default paths relative to the project
    KEYS_DIR = r'C:\DizertatieFW\STM32CubeH7RS\Projects\NUCLEO-H7S3L8\ROT_Provisioning\OEMiROT\Keys'
    SIGN_KEY_FILE = 'OEMiROT_Authentication.pem'
    ENC_KEY_FILE = 'OEMiROT_Encryption_Pub.pem'

    # MCUboot image parameters (matching our bootloader configuration)
    HEADER_SIZE = 0x400
    SLOT_SIZE = 0x20000
    ALIGN = 16
    MAGIC = 0x96f3b83d

    def __init__(self, keys_dir=None):
        self.keys_dir = keys_dir or self.KEYS_DIR
        self._sign_key = None
        self._enc_key = None
        self._log = []

    def _log_event(self, event, details=""):
        entry = {
            "timestamp": datetime.now(timezone.utc).isoformat(),
            "event": event,
            "details": details
        }
        self._log.append(entry)
        print(f"[HSM] {event}: {details}")

    def initialize(self):
        """Load keys from secure storage (simulated from PEM files)."""
        sign_path = os.path.join(self.keys_dir, self.SIGN_KEY_FILE)
        enc_path = os.path.join(self.keys_dir, self.ENC_KEY_FILE)

        if not os.path.exists(sign_path):
            raise FileNotFoundError(f"Signing key not found: {sign_path}")
        if not os.path.exists(enc_path):
            raise FileNotFoundError(f"Encryption key not found: {enc_path}")

        self._sign_key = load_key(sign_path)
        self._enc_key = load_key(enc_path)

        self._log_event("INIT", f"Keys loaded from {self.keys_dir}")
        self._log_event("KEY_INFO", f"Signing key: {type(self._sign_key).__name__}")
        self._log_event("KEY_INFO", f"Encryption key: {type(self._enc_key).__name__}")
        return True

    def _create_image(self, version='1.2.0'):
        """Create a configured MCUboot Image object."""
        return image.Image(
            version=decode_version(version),
            header_size=self.HEADER_SIZE,
            pad_header=True,
            pad=True,
            confirm=False,
            align=self.ALIGN,
            slot_size=self.SLOT_SIZE,
            max_sectors=None,
            overwrite_only=True,
            endian='little',
            load_addr=None,
            rom_fixed=None,
            erased_val=None,
            save_enctlv=False,
            security_counter='auto',
            magic_val=self.MAGIC,
            no_pad_tlv=False,
        )

    def sign_firmware(self, input_bin, output_bin, version='1.2.0'):
        """Sign firmware (plaintext) — used for OPEN state flashing."""
        if self._sign_key is None:
            raise RuntimeError("HSM not initialized. Call initialize() first.")

        img = self._create_image(version)
        img.load(input_bin)

        input_hash = hashlib.sha256(open(input_bin, 'rb').read()).hexdigest()
        self._log_event("SIGN_START", f"Input: {os.path.basename(input_bin)} "
                        f"({os.path.getsize(input_bin)} bytes, SHA256:{input_hash[:16]}...)")

        # Sign only (no encryption key)
        img.create(self._sign_key, 'hash', None,
                   dependencies=None, sw_type=None,
                   custom_tlvs={}, clear=False, licence='0')

        img.save(output_bin, None)

        out_size = os.path.getsize(output_bin)
        out_hash = hashlib.sha256(open(output_bin, 'rb').read()).hexdigest()
        self._log_event("SIGN_COMPLETE", f"Output: {os.path.basename(output_bin)} "
                        f"({out_size} bytes, SHA256:{out_hash[:16]}...)")
        return out_size

    def encrypt_and_sign_firmware(self, input_bin, output_bin, version='1.2.0'):
        """Sign AND encrypt firmware — demonstrates full production pipeline."""
        if self._sign_key is None or self._enc_key is None:
            raise RuntimeError("HSM not initialized. Call initialize() first.")

        img = self._create_image(version)
        img.load(input_bin)

        input_hash = hashlib.sha256(open(input_bin, 'rb').read()).hexdigest()
        self._log_event("ENC_SIGN_START", f"Input: {os.path.basename(input_bin)} "
                        f"({os.path.getsize(input_bin)} bytes, SHA256:{input_hash[:16]}...)")

        # Sign + encrypt (pass encryption public key)
        img.create(self._sign_key, 'hash', self._enc_key,
                   dependencies=None, sw_type=None,
                   custom_tlvs={}, clear=False, licence='0')

        img.save(output_bin, None)

        out_size = os.path.getsize(output_bin)
        out_hash = hashlib.sha256(open(output_bin, 'rb').read()).hexdigest()
        self._log_event("ENC_SIGN_COMPLETE", f"Output: {os.path.basename(output_bin)} "
                        f"({out_size} bytes, SHA256:{out_hash[:16]}...)")
        return out_size

    def sign_and_encrypt_firmware(self, input_bin, output_signed, output_encrypted,
                                   version='1.2.0'):
        """
        Full HSM pipeline: produce both signed-only and encrypted+signed images.
        Returns dict with sizes and hashes for audit log.
        """
        self._log_event("PIPELINE_START", f"Version {version}")

        signed_size = self.sign_firmware(input_bin, output_signed, version)
        encrypted_size = self.encrypt_and_sign_firmware(input_bin, output_encrypted, version)

        result = {
            "version": version,
            "input": os.path.basename(input_bin),
            "input_size": os.path.getsize(input_bin),
            "signed_image": os.path.basename(output_signed),
            "signed_size": signed_size,
            "encrypted_image": os.path.basename(output_encrypted),
            "encrypted_size": encrypted_size,
        }

        self._log_event("PIPELINE_COMPLETE", json.dumps(result, indent=2))
        return result

    def get_audit_log(self):
        """Return the HSM operation audit log."""
        return self._log

    def save_audit_log(self, path):
        """Save audit log to JSON file."""
        with open(path, 'w') as f:
            json.dump(self._log, f, indent=2)
        self._log_event("AUDIT_SAVED", path)


def main():
    """Standalone execution — generates both signed and encrypted images."""
    BINARY_DIR = r'C:\DizertatieFW\STM32CubeH7RS\Projects\NUCLEO-H7S3L8\Applications\ROT\SecureOTA_App\Binary'

    input_bin = os.path.join(BINARY_DIR, 'SecureOTA_App.bin')
    output_signed = os.path.join(BINARY_DIR, 'SecureOTA_App_signed.bin')
    output_encrypted = os.path.join(BINARY_DIR, 'SecureOTA_App_enc_sign.bin')
    audit_log = os.path.join(BINARY_DIR, 'hsm_audit_log.json')

    if not os.path.exists(input_bin):
        print(f"ERROR: {input_bin} not found. Build the project first.")
        sys.exit(1)

    print("=" * 60)
    print("  HSM Simulator — Secure Supply Chain Firmware Signing")
    print("=" * 60)
    print()

    hsm = HSMSimulator()
    hsm.initialize()
    print()

    result = hsm.sign_and_encrypt_firmware(
        input_bin, output_signed, output_encrypted, version='1.2.0'
    )

    hsm.save_audit_log(audit_log)

    print()
    print("=" * 60)
    print("  Results:")
    print(f"    Plaintext signed:  {result['signed_image']} ({result['signed_size']} bytes)")
    print(f"    Encrypted+signed:  {result['encrypted_image']} ({result['encrypted_size']} bytes)")
    print(f"    Audit log:         hsm_audit_log.json")
    print()
    print("  NOTE: For OPEN state (0x39), flash the plaintext signed image.")
    print("        The encrypted image demonstrates the production pipeline.")
    print("        In CLOSED/LOCKED state, MCE would decrypt it at runtime.")
    print("=" * 60)


if __name__ == '__main__':
    main()
