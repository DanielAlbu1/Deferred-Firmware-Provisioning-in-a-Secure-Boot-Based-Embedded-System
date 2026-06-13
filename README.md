# Secure OTA Provisioning Demo (STM32H7S3 / NUCLEO-H7S3L8)

This repository contains a focused, presentation-ready implementation of a secure firmware provisioning and OTA update flow built on STM32 OEMiROT + MCUboot image format.

## Project Goals

- demonstrate a practical secure boot chain with signed firmware images
- provision required OEMiROT OBKeys on target
- deliver update image over Ethernet (TCP)
- provide a simple operator GUI for live demos

## Scope Included

- secure provisioning application: `SecureOTA_App`
- validation firmware: `Blinky_App`
- OEMiROT provisioning scripts/config: `ROT_Provisioning/OEMiROT`

## Repository Layout

- `Projects/NUCLEO-H7S3L8/Applications/ROT/SecureOTA_App`
  - secure provisioning app (network + OTA receive + image handoff)
- `Projects/NUCLEO-H7S3L8/Applications/ROT/Blinky_App`
  - minimal signed payload used for end-to-end validation
- `Projects/NUCLEO-H7S3L8/ROT_Provisioning/OEMiROT`
  - OBKey provisioning scripts and configuration XML files

## Demo Flow

1. Factory step (SWD / HotPlug)
   - provision OBKeys
   - flash signed `SecureOTA_App`
2. Deployment step (Ethernet)
   - select any `.bin` payload
   - sign locally with selected `.pem` private key
   - send OTA image via TCP to target
3. Target validation
   - image authenticity is checked by secure boot chain
   - accepted image is installed and booted

## GUI Entry Point

- script: `Projects/NUCLEO-H7S3L8/Applications/ROT/SecureOTA_App/Scripts/demo_gui.py`
- dependency: `pyserial`

```bash
pip install pyserial
python Projects/NUCLEO-H7S3L8/Applications/ROT/SecureOTA_App/Scripts/demo_gui.py
```

## Security Notes

- private keys (`*.pem`) are intentionally excluded from version control
- generated OBK and image binaries are excluded from version control
- this repository is intended for demonstration and technical review; production hardening depends on final product state, key custody, and deployment policy

## Audience

This codebase is curated for technical review, architecture walkthroughs, and demo reproducibility.

## Additional Documents

- Licensing: `LICENSE.md`
- Attribution: `NOTICE.md`
- Contribution guide: `CONTRIBUTING.md`
- Changelog: `CHANGELOG.md`
- Architecture: `docs/ARCHITECTURE.md`
- Demo runbook: `docs/DEMO_RUNBOOK.md`
- GitHub publish pack: `docs/GITHUB_PUBLISH.md`
