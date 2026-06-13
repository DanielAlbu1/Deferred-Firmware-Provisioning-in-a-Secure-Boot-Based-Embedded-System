# GitHub Publish Pack

Use this content directly when creating the public repository on your personal GitHub account.

## Repository Name

`stm32-secure-ota-provisioning-demo`

## About Description (copy/paste)

Secure provisioning + OTA firmware update demo on STM32H7S3 (NUCLEO-H7S3L8), using OEMiROT OBKey provisioning and signed MCUboot-format images.

## Topics (copy/paste)

`stm32` `stm32h7` `embedded` `firmware` `secure-boot` `ota` `mcuboot` `cybersecurity` `nucleo` `tcp`

## Suggested Website Field

Leave empty or add your thesis/project page link.

## First Release Tag

`v1.0.0`

## Release Title

`v1.0.0 - Secure OTA Demo Baseline`

## Release Notes (copy/paste)

### Highlights
- End-to-end secure provisioning and OTA update demo on NUCLEO-H7S3L8
- Factory step for OBKey provisioning + SecureOTA app flash
- Deployment step for local image signing and TCP OTA delivery
- Operator GUI with COM/IP configuration and serial monitor

### Documentation
- Architecture overview available in `docs/ARCHITECTURE.md`
- Demo runbook available in `docs/DEMO_RUNBOOK.md`

### Security and Compliance
- Private keys and generated provisioning artifacts are excluded
- Licensing and attribution documented in `LICENSE.md` and `NOTICE.md`

## Local Commands Before Push

```bash
git status
git log --oneline -5
```

## Push Commands (after creating empty GitHub repo)

```bash
git remote add origin https://github.com/<your-user>/<your-repo>.git
git push -u origin main
git tag v1.0.0
git push origin v1.0.0
```
