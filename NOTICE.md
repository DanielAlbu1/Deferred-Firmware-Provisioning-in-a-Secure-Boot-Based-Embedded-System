# Notice and Attribution

This repository contains project code and configuration derived from the STM32CubeH7RS package and adapted for a focused secure OTA demonstration on NUCLEO-H7S3L8.

## Upstream Origin

- Vendor package: STM32CubeH7RS (STMicroelectronics)
- Target family: STM32H7RS
- Used subset: ROT applications, provisioning scripts, and demo tooling

## Licensing

- Root license for this repository follows ST SLA0044 terms in LICENSE.md.
- Third-party components (for example MCUboot, LwIP, mbed-crypto, CMSIS) keep their own licenses in their upstream projects/packages.

## Exclusions

For security and compliance reasons, this public repository excludes:

- private signing keys (`*.pem`)
- generated provisioning OBK artifacts (`*.obk`)
- generated firmware artifacts (`*.bin`, `*.hex`, `*.elf`)
