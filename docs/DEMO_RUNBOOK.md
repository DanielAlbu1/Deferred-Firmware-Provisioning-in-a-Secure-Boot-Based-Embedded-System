# Demo Runbook

## 1. Preparation

- connect target board and ST-Link
- confirm serial port in GUI (`COM` field)
- ensure signing key path is valid (`.pem`)

## 2. Step 1 - Factory Provisioning

- run step 1 from GUI
- expected actions:
  - OBKeys provisioning
  - SecureOTA image flash
- after completion, press `NRST`

## 3. Step 2 - OTA Deployment

- choose firmware `.bin`
- choose signing key `.pem`
- run step 2
- expected actions:
  - local image signing
  - TCP transfer to target
  - target response `OK...`

## 4. Verification

- watch serial monitor output
- confirm update acceptance and reboot
- confirm expected application behavior on board

## Common Operator Errors

- invalid COM port
- missing key file
- missing firmware file
- wrong target IP
