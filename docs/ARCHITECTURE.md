# Architecture Overview

## High-Level Components

- OEMiROT boot chain and OBKey configuration
- SecureOTA application (`SecureOTA_App`)
- OTA payload image (`Blinky_App`)
- Operator GUI (`demo_gui.py`)

## Data Flow

1. Factory provisioning phase
   - program OBKeys using CubeProgrammer (AP1 HotPlug)
   - flash signed SecureOTA image in external flash
2. Deployment phase
   - operator selects firmware binary and signing key
   - image is signed in MCUboot format
   - image is sent to target over TCP (`OTA_PORT=5000`)
3. Verification and boot
   - secure boot chain validates image authenticity
   - accepted image is installed and executed

## Security-Relevant Assets

- signing private key (`.pem`) used by `imgtool`
- OBKey artifacts (`.obk`) for target provisioning
- signed firmware images (`*_signed.bin`)

These artifacts are excluded from version control by default.

## Deployment Assumptions

- target board: NUCLEO-H7S3L8
- product state is configured externally according to lab policy
- network path allows TCP transfer to target OTA port
