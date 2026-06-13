# Secure OTA Demo (NUCLEO-H7S3L8)

Acesta este proiectul meu de demo pentru provisioning securizat si update OTA pe STM32H7S3.

## Ce am facut

- flux de provisioning cu OBKeys (OEMiROT)
- aplicatie SecureOTA care primeste firmware prin TCP
- verificare semnatura firmware (MCUboot format)
- GUI simplu pentru demo live (fabrica -> deployment)
- aplicatie Blinky pentru validare rapida dupa update

## Structura utila

- `Projects/NUCLEO-H7S3L8/Applications/ROT/SecureOTA_App` - aplicatia principala
- `Projects/NUCLEO-H7S3L8/Applications/ROT/Blinky_App` - firmware de test
- `Projects/NUCLEO-H7S3L8/ROT_Provisioning/OEMiROT` - scripturi/config provisioning

## Rulare demo GUI

1. Instaleaza dependinta Python:
   - `pip install pyserial`
2. Ruleaza GUI:
   - `python Projects/NUCLEO-H7S3L8/Applications/ROT/SecureOTA_App/Scripts/demo_gui.py`

In GUI:
- Pasul 1: programeaza OBKeys + SecureOTA
- Pasul 2: selecteaza `.bin` si cheia `.pem`, apoi trimite OTA

## Note

- In acest repo nu am inclus chei private (`.pem`) si fisiere OBK generate.
- Pentru hardware am folosit NUCLEO-H7S3L8.
