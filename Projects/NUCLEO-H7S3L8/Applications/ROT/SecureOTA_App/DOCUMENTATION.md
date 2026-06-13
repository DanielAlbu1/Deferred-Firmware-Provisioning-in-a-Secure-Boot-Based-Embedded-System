# Secure Supply Chain Boot — Documentație Completă

## Proiect Disertație: Actualizare Firmware OTA Securizată pe STM32H7S3L8

---

## 1. Prezentare Generală a Sistemului

Sistemul implementează o soluție completă de **boot securizat** și **actualizare firmware Over-The-Air (OTA)** pe platforma NUCLEO-H7S3L8 (microcontroler STM32H7S3L8HxH, Cortex-M7).

Lanțul de boot securizat garantează că:
- Doar firmware-ul **semnat criptografic** cu cheia corectă poate rula pe dispozitiv
- Cheia privată de semnare **nu părăsește niciodată** serverul de dezvoltare
- Actualizările se fac prin Ethernet, fără acces fizic la dispozitiv
- Firmware-ul este verificat cu **SHA-256 (hardware)** + **ECDSA-P256** înainte de instalare

### Componentele Principale

| Componentă | Rol | Locație |
|---|---|---|
| **OEMiROT_Boot** | Bootloader securizat (MCUboot) | Flash intern 0x08000000 |
| **SecureOTA_App** | Aplicația principală (OTA + Ethernet) | Flash extern → SRAM3 |
| **do_sign.py** | Semnare firmware cu cheie ECDSA-P256 | PC (script Python) |
| **ota_server.py** | Client OTA - trimite firmware pe TCP | PC (script Python) |

---

## 2. Harta Memoriei

### 2.1 Microcontrolerul STM32H7S3L8HxH

```
┌──────────────────────────────────────────────────────────┐
│                    FLASH INTERN (64 KB)                    │
│  0x08000000 ┌────────────────────────────────────────┐    │
│             │     OEMiROT_Boot (Bootloader)          │    │
│             │     ~60 KB cod MCUboot                  │    │
│             │     Verifică semnătura, copiază în SRAM │    │
│  0x0800FFFF └────────────────────────────────────────┘    │
└──────────────────────────────────────────────────────────┘

┌──────────────────────────────────────────────────────────┐
│                    FLASH EXTERN (32 MB)                    │
│              MX25UW25645GXD pe XSPI Port 2                │
│              Mapare memorie: 0x90000000                    │
│                                                            │
│  0x90000000 ┌────────────────────────────────────────┐    │
│             │     PRIMARY SLOT (128 KB)               │    │
│             │     ┌─────────────────────────┐         │    │
│             │     │ MCUboot Header (1 KB)   │ 0x400   │    │
│             │     │ Firmware App (~103 KB)   │         │    │
│             │     │ TLV (semnătură + hash)   │         │    │
│             │     │ Padding → 128 KB         │         │    │
│             │     └─────────────────────────┘         │    │
│  0x9001FFFF └────────────────────────────────────────┘    │
│                                                            │
│  0x90020000 ┌────────────────────────────────────────┐    │
│             │     SECONDARY SLOT (128 KB)             │    │
│             │     Slot temporar pentru OTA             │    │
│             │     (gol în funcționare normală)         │    │
│  0x9003FFFF └────────────────────────────────────────┘    │
│                                                            │
│  0x90040000 ┌────────────────────────────────────────┐    │
│             │     SCRATCH AREA (nefolosit în          │    │
│             │     modul OVERWRITE_ONLY)               │    │
│             └────────────────────────────────────────┘    │
│             │                                         │    │
│  0x91FFFFFF │     Restul flash-ului (nefolosit)       │    │
└──────────────────────────────────────────────────────────┘

┌──────────────────────────────────────────────────────────┐
│                       SRAM (RAM)                          │
│                                                            │
│  DTCM: 0x20000000 - 0x2000FFFF (64 KB)                   │
│  ├── Stack (crește de la 0x20010000 în jos)                │
│  └── Heap (1 KB)                                           │
│                                                            │
│  SRAM1 AXI: 0x24000000 - 0x2401FFFF (128 KB)             │
│  ├── .data (variabile inițializate)                        │
│  ├── .bss (variabile neinițializate)                       │
│  └── LwIP buffers, image_buffer (128 KB pt OTA)           │
│                                                            │
│  SRAM2 AXI: 0x24020000 - 0x2403FFFF (128 KB)             │
│  └── Continuare .data/.bss                                 │
│                                                            │
│  SRAM3 AXI: 0x24040000 - 0x2405FFFF (128 KB)             │
│  ├── [0x24040000-0x240403FF] MCUboot header (copiat)      │
│  ├── [0x24040400-0x2405FFFF] COD APLICAȚIE (execuție)     │
│  └── Bootloader-ul copiază aici din Primary Slot           │
│                                                            │
│  AHB SRAM: 0x30000000 - 0x30007FFF (32 KB)               │
│  ├── [0x30000000-0x300001FF] ETH RX DMA Descriptori       │
│  ├── [0x30000200-0x300003FF] ETH TX DMA Descriptori       │
│  ├── [0x30000400-0x30007EFF] LwIP RX Pool + diagnostice   │
│  └── [0x30007F00-0x30007FFF] Debug diagnostice XSPI/OTA   │
└──────────────────────────────────────────────────────────┘
```

### 2.2 Configurare Bootloader

| Parametru | Valoare | Descriere |
|---|---|---|
| `MCUBOOT_OVERWRITE_ONLY` | Definit | Mod overwrite (nu swap) |
| `OEMIROT_LOAD_AND_RUN` | `LOAD_AND_RUN_INT_RAM` | Copiază în SRAM3 și execută |
| `FLASH_PARTITION_SIZE` | 0x20000 (128 KB) | Dimensiune slot |
| `BL2_HEADER_SIZE` | 0x400 (1 KB) | Header MCUboot |
| `BL2_TRAILER_SIZE` | 0x2000 (8 KB) | Trailer MCUboot |
| `MCUboot Magic` | 0x96F3B83D | Identificator header valid |
| `PRODUCT_STATE` | 0x39 (OPEN) | Starea dispozitivului |

---

## 3. Fluxul de Boot (Boot Flow)

```
  ┌─────────────────────────┐
  │     RESET / Power On    │
  └───────────┬─────────────┘
              │
              ▼
  ┌─────────────────────────┐
  │   OEMiROT_Boot          │
  │   (Flash intern          │
  │    0x08000000)           │
  │                          │
  │  1. Inițializare HW      │
  │  2. Config XSPI flash    │
  │  3. Citire Primary Slot   │
  │     (0x90000000)         │
  │  4. Verifică semnătura   │
  │     MCUboot              │
  │  5. Verifică Secondary    │
  │     Slot (0x90020000)    │
  │     → Dacă valid:        │
  │       Overwrite Primary   │
  │       cu Secondary       │
  └───────────┬─────────────┘
              │ (LOAD_AND_RUN_INT_RAM)
              ▼
  ┌─────────────────────────┐
  │  memcpy Primary → SRAM3  │
  │  (128 KB de la           │
  │   0x90000000 la          │
  │   0x24040000)            │
  └───────────┬─────────────┘
              │
              ▼
  ┌─────────────────────────┐
  │  Jump la SRAM3           │
  │  VTOR = 0x24040400       │
  │  (după MCUboot header)   │
  └───────────┬─────────────┘
              │
              ▼
  ┌─────────────────────────┐
  │   SecureOTA_App          │
  │   (rulează din SRAM3)    │
  │                          │
  │  1. Init sistem          │
  │  2. Init Ethernet/LwIP   │
  │  3. Init XSPI flash      │
  │  4. Clear secondary hdr  │
  │  5. Start OTA server     │
  │     (TCP port 5000)      │
  │  6. DHCP → 192.168.1.102 │
  │  7. Main loop:            │
  │     - Polling LwIP       │
  │     - Ascultă OTA        │
  └─────────────────────────┘
```

### Notă Importantă: De ce aplicația face copia secondary→primary

Bootloader-ul OEMiROT_Boot are un driver XSPI intern care **nu funcționează corect** cu configurația XSPIM (multiplexor) de pe NUCLEO-H7S3L8 (flash-ul este pe Port 2, nu Port 1). Din acest motiv, mecanismul standard MCUboot de copiere secondary→primary din bootloader eșuează.

**Soluția implementată**: Aplicația SecureOTA_App face ea însăși copia:
1. Primește firmware-ul nou prin OTA → scrie în Secondary Slot
2. Citește Secondary Slot în RAM (128 KB)
3. Șterge Primary Slot
4. Scrie din RAM în Primary Slot
5. Verifică (read-back compare)
6. Șterge Secondary Slot
7. Reboot → Bootloader-ul găsește Primary valid, Secondary gol → boot normal

---

## 4. Fluxul de Actualizare OTA (OTA Update Flow)

```
  PC (ota_server.py)                    Board (SecureOTA_App)
  ─────────────────                     ─────────────────────
       │                                        │
       │   1. Conectare TCP port 5000            │
       │ ──────────────────────────────────────► │
       │                                        │
       │   2. Trimite 4 bytes (dimensiune LE)    │
       │ ──────────────────────────────────────► │
       │                                        │
       │   3. Trimite imagine semnată (128 KB)   │
       │ ──────────────────────────────────────► │
       │                                  ┌─────┤
       │                                  │ 4. Verificare:
       │                                  │    SHA-256 (HW)
       │                                  │    ECDSA-P256
       │                                  └─────┤
       │                                        │
       │   5. Răspuns "OK:v1.2.0\n"             │
       │ ◄────────────────────────────────────── │
       │                                        │
       │                                  ┌─────┤
       │                                  │ 6. Scrie în Secondary Slot
       │                                  │    (0x90020000, 32 sectoare)
       │                                  └─────┤
       │                                        │
       │                                  ┌─────┤
       │                                  │ 7. INSTALL:
       │                                  │    - Citire secondary → RAM
       │                                  │    - Ștergere primary
       │                                  │    - Scriere RAM → primary
       │                                  │    - Verificare read-back
       │                                  │    - Ștergere secondary
       │                                  └─────┤
       │                                        │
       │                                  ┌─────┤
       │                                  │ 8. NVIC_SystemReset()
       │                                  └─────┤
       │                                        │
       │                               (Reboot) │
       │                                        │
       │                                  ┌─────┤
       │                                  │ 9. OEMiROT_Boot:
       │                                  │    Validează primary
       │                                  │    Copiază → SRAM3
       │                                  │    Jump la app
       │                                  └─────┤
       │                                        │
       │   10. Ping OK                          │
       │ ◄─────────────────────────────────────►│
```

### Timpii Măsurați

| Etapă | Durată |
|---|---|
| Transfer TCP (128 KB) | ~0.1-0.2s (~1 MB/s) |
| Verificare SHA-256 + ECDSA | < 0.5s |
| Scriere secondary slot (32 sectoare) | ~3s |
| Instalare (citire + ștergere + scriere + verificare) | ~8-10s |
| Reboot + boot complet | ~5-8s |
| **Total ciclu OTA** | **~15-20s** |

---

## 5. Securitatea Sistemului

### Schema de Semnare

```
    HQ (Trusted)                    Factory / Field
    ────────────                    ───────────────
    
    Cheie privată ECDSA-P256        Cheie publică ECDSA-P256
    (OEMiROT_Authentication.pem)    (în OBKeys, provizionată)
           │                                │
           ▼                                ▼
    ┌──────────────┐               ┌──────────────────┐
    │  do_sign.py   │               │   SecureOTA_App   │
    │  Semnare:     │               │   Verificare:     │
    │  - SHA-256    │               │   - SHA-256 (HW)  │
    │  - ECDSA sign │               │   - ECDSA verify  │
    └──────┬───────┘               └──────────────────┘
           │
           ▼
    firmware_signed.bin
    (header MCUboot + payload + TLV cu semnătură)
```

### Proprietăți de Securitate

1. **Autenticitate**: ECDSA-P256 garantează că firmware-ul vine de la sursa autorizată
2. **Integritate**: SHA-256 detectează orice modificare a firmware-ului
3. **Anti-rollback**: Contorul de securitate previne revenirea la versiuni vechi
4. **Cheia privată izolată**: Nu părăsește niciodată serverul de dezvoltare
5. **Verificare hardware**: SHA-256 calculat de perifericul HASH al MCU-ului (nu software)

---

## 6. Structura Fișierelor Proiectului

```
Projects/NUCLEO-H7S3L8/Applications/ROT/
├── CMakeLists.txt                  # Build system root
├── CMakePresets.json               # Preset-uri CMake
├── cmake/
│   └── arm-none-eabi-gcc.cmake     # Toolchain file
│
├── OEMiROT_Boot/                   # BOOTLOADER (nu se modifică)
│   ├── Inc/
│   │   ├── boot_hal_cfg.h          # Configurare: OVERWRITE_ONLY, LOAD_AND_RUN
│   │   ├── flash_layout.h          # Harta flash: sloturi, dimensiuni
│   │   └── region_defs.h           # Adrese memorie: SRAM, DTCM, etc.
│   ├── Src/
│   │   ├── boot_hal.c              # Boot flow: validare, copiere, jump
│   │   ├── low_level_ext_flash.c   # Driver flash extern
│   │   └── low_level_security.c    # Protecții securitate
│   └── Binary/
│       └── OEMiROT_Boot.elf        # Bootloader compilat
│
├── SecureOTA_App/                   # APLICAȚIA PRINCIPALĂ
│   ├── CMakeLists.txt               # Build config
│   ├── STM32H7S3L8HXH_LoadAndRun.ld # Linker script (SRAM3 exec)
│   │
│   ├── Inc/                         # Header files
│   │   ├── main.h                   # Defines, GPIO pins
│   │   ├── ota_update.h             # API OTA server
│   │   ├── crypto_verify.h          # API verificare criptografică
│   │   ├── ethernetif.h             # Interfață Ethernet LwIP
│   │   ├── lwip.h / lwipopts.h     # Configurare LwIP
│   │   ├── lan8742_conf.h          # Config PHY Ethernet
│   │   ├── stm32h7rsxx_hal_conf.h  # Config HAL
│   │   ├── stm32h7rsxx_it.h        # Handlere întreruperi
│   │   ├── mcuboot_image.h         # Structuri header MCUboot
│   │   └── mbedtls_user_config.h   # Config mbed-crypto
│   │
│   ├── Src/                         # Fișiere sursă
│   │   ├── main.c                   # Entry point, init, main loop
│   │   ├── ota_update.c             # Server TCP OTA + instalare
│   │   ├── crypto_verify.c          # SHA-256 HW + ECDSA-P256
│   │   ├── ethernetif.c             # Driver Ethernet LAN8742
│   │   ├── lwip.c                   # Inițializare stack LwIP
│   │   ├── stm32h7rsxx_hal_msp.c   # Configurare pini (XSPI, ETH, UART)
│   │   ├── stm32h7rsxx_it.c        # Handlere întreruperi (SysTick)
│   │   ├── startup_stm32h7s3l8hx.s # Startup assembly (vector table)
│   │   ├── system_stm32h7rsxx.c    # SystemInit, clock update
│   │   ├── syscalls.c              # Stubs syscall (printf → UART)
│   │   └── sysmem.c                # Memory management stubs
│   │
│   ├── Binary/                      # Binare compilate
│   │   ├── do_sign.py               # Script semnare firmware
│   │   ├── SecureOTA_App.bin        # Binary raw (nesemnat)
│   │   └── SecureOTA_App_signed.bin # Binary semnat (pentru flash/OTA)
│   │
│   ├── Scripts/                     # Scripturi utilitare
│   │   ├── ota_server.py            # Client OTA (trimite firmware)
│   │   └── factory_provisioning.bat # Script provizionare fabrică
│   │
│   └── build/                       # Directorul de build CMake
│       ├── SecureOTA_App.elf        # Executabil final
│       ├── SecureOTA_App.hex        # Format Intel HEX
│       ├── SecureOTA_App.map        # Hartă linker
│       └── [fișiere CMake/ninja]
│
└── STiROT_iLoader/                  # Loader STiROT (nu se modifică)
```

---

## 7. Fișierele Sursă — Descriere Detaliată

### main.c
- **Rol**: Punct de intrare al aplicației, inițializare hardware, bucla principală
- **Secvență init**:
  1. `__enable_irq()` — Activează întreruperile
  2. MPU config (regiuni memorie, TEX=1 pentru device memory)
  3. I-Cache și D-Cache activate
  4. SystemClock config (PLL2 pt XSPI 200 MHz, PLL3 pt ETH 50 MHz)
  5. GPIO init (LED-uri, UART)
  6. UART4 init (115200 baud, printf pe COM3)
  7. `crypto_init()` — Inițializare SHA-256 HW + mbed-crypto
  8. `MX_LWIP_Init()` — Stack Ethernet + DHCP
  9. `MX_XSPI1_Init()` — Flash extern SPI mode (JEDEC C2 81 39)
  10. `ota_clear_secondary_header()` — Curăță header vechi din secondary
  11. `ota_server_init(5000)` — Pornire server TCP OTA
- **Main loop**: Polling LwIP + health check XSPI periodic + verificare OTA pending

### ota_update.c
- **Rol**: Server TCP OTA complet — recepție, verificare, scriere flash, instalare
- **Funcții cheie**:
  - `ota_server_init()` — Creează PCB TCP, bind pe port 5000, listen
  - `ota_recv_cb()` — Callback recepție: acumulează date, verifică semnătura
  - `ota_write_image_to_flash()` — Scrie în secondary slot (SPI 1-1-1)
  - `ota_install_update()` — **Copiază secondary→primary**: citire→RAM, ștergere primary, scriere, verificare, ștergere secondary, reboot
  - `ota_clear_secondary_header()` — Șterge header MCUboot vechi la boot
  - Flash primitives: `flash_read_data()`, `flash_write_enable()`, `flash_wait_ready()`, `flash_erase_sector_cmd()`, `flash_program_page()`

### crypto_verify.c
- **Rol**: Verificare criptografică a imaginii firmware
- **Pipeline**: Parse MCUboot TLV → extrage SHA-256 și semnătură ECDSA → calculează SHA-256 cu perifericul HASH al MCU-ului → verifică semnătura ECDSA cu mbed-crypto
- **Cheie publică**: Încorporată în binary din `OEMiROT_Authentication.pem`

### ethernetif.c
- **Rol**: Driver Ethernet low-level, interfață între HAL ETH și LwIP
- **PHY**: LAN8742 pe RMII (50 MHz de la PLL3)
- **DMA**: Descriptori în AHB SRAM (0x30000000), non-cacheable

### MX_XSPI1_Init() (în main.c)
- **Faza 1**: Config MACRONIX/DTR/DHQC → trimite Reset OPI-DTR → aduce flash-ul în mod SPI
- **Faza 2**: Config MICRON/STR → comunicare SPI 1-1-1 (cmd 8-bit, addr 32-bit)
- **XSPIM**: `XSPIM->CR = 0` (dezactivează MUX/SWAP setate de bootloader)
- **JEDEC ID acceptat**: C2 81 39 (MX25UW25645GXD, varianta xSPI)

---

## 8. Hardware

### Placa: NUCLEO-H7S3L8 Rev B02

| Componentă | Specificații |
|---|---|
| MCU | STM32H7S3L8HxH, Cortex-M7, 600 MHz |
| Flash intern | 64 KB (0x08000000) |
| Flash extern | MX25UW25645GXD 32 MB, XSPI Port 2 |
| RAM | DTCM 64KB + SRAM1-3 384KB + AHB 32KB |
| Ethernet | LAN8742 PHY, RMII, 100 Mbit |
| Debug | ST-Link V3 (SWD + UART pe COM3) |
| LED-uri | Verde (PO1), Galben (PM2), Roșu (PO5) |

### Conexiuni de Rețea

| Parametru | Valoare |
|---|---|
| IP Board | 192.168.1.102 (DHCP sau static) |
| IP PC | 192.168.1.101 |
| Gateway | 192.168.1.1 |
| TCP Port OTA | 5000 |

---

## 9. Ghid Comenzi — De la Zero la OTA Funcțional

### Instrumente Necesare

- **STM32CubeProgrammer** (CLI): `C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe`
- **External Flash Loader**: `C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\ExternalLoader\MX25UW25645G_NUCLEO-H7S3L8-XSPIM1-OBL.stldr`
- **GCC ARM**: `C:\ST\STM32CubeIDE_2.0.0\STM32CubeIDE\plugins\...\tools\bin\arm-none-eabi-gcc.exe` (13.3.1)
- **CMake**: 3.28+ cu Ninja
- **Python**: 3.x (pentru do_sign.py și ota_server.py)

### Variabile (pentru copiere în PowerShell)
```powershell
$CLI = "C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"
$EL  = "C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\ExternalLoader\MX25UW25645G_NUCLEO-H7S3L8-XSPIM1-OBL.stldr"
$ROOT = "C:\DizertatieFW\STM32CubeH7RS\Projects\NUCLEO-H7S3L8\Applications\ROT\SecureOTA_App"
```

---

### Pasul 1: Build Firmware

```powershell
# 1a. Configurare CMake (doar prima dată)
cd "$ROOT\.."
cmake --preset default

# 1b. Compilare
cd "$ROOT\build"
cmake --build .

# 1c. Strip BOM din response file (necesar pe Windows)
$rsp = "$ROOT\build\CMakeFiles\SecureOTA_App.rsp"
$b = [System.IO.File]::ReadAllBytes($rsp)
if ($b[0] -eq 0xEF) { [System.IO.File]::WriteAllBytes($rsp, $b[3..($b.Length-1)]) }

# 1d. Link manual (dacă cmake --build eșuează la link)
cd "$ROOT\build"
cmd /c "cd /d $PWD && arm-none-eabi-gcc.exe -O3 -DNDEBUG -mcpu=cortex-m7 -mfpu=fpv5-d16 -mfloat-abi=hard -mthumb --specs=nosys.specs -T$ROOT/STM32H7S3L8HXH_LoadAndRun.ld -Wl,-Map=SecureOTA_App.map,--cref -Wl,--gc-sections -Wl,--no-warn-rwx-segments -lm @CMakeFiles\SecureOTA_App.rsp -o SecureOTA_App.elf && arm-none-eabi-objcopy -O binary SecureOTA_App.elf ..\Binary\SecureOTA_App.bin"
```

### Pasul 2: Semnare Firmware

```powershell
cd "$ROOT\Binary"
python do_sign.py
# Output: SecureOTA_App_signed.bin (131072 bytes = 128 KB)
```

### Pasul 3: Programare Inițială (Flash via SWD)

```powershell
# 3a. Flash bootloader în flash intern (dacă e necesar)
& $CLI -c port=SWD mode=UR -d "$ROOT\..\OEMiROT_Boot\Binary\OEMiROT_Boot.bin" 0x08000000 -v

# 3b. Flash aplicația semnată în primary slot (flash extern)
& $CLI -c port=SWD mode=UR -el $EL -d "$ROOT\Binary\SecureOTA_App_signed.bin" 0x90000000 -v

# 3c. Curăță secondary slot (scrie 0xFF la primul sector)
$blank = New-Object byte[] 4096; for ($i=0; $i -lt 4096; $i++) { $blank[$i] = 0xFF }
[System.IO.File]::WriteAllBytes("$env:TEMP\blank_4k.bin", $blank)
& $CLI -c port=SWD mode=UR -el $EL -d "$env:TEMP\blank_4k.bin" 0x90020000 -v

# 3d. Reset board
& $CLI -c port=SWD mode=NORMAL -rst
```

### Pasul 4: Verificare Boot

```powershell
# Așteaptă 10 secunde pentru boot + DHCP
Start-Sleep -Seconds 10

# Verifică conectivitate
ping -n 3 192.168.1.102
# Rezultat așteptat: 3 replies, 0% loss

# (Opțional) Captură UART pentru a vedea mesajele de boot
$port = New-Object System.IO.Ports.SerialPort("COM3", 115200, "None", 8, "One")
$port.ReadTimeout = 1000; $port.Open()
$deadline = [DateTime]::Now.AddSeconds(15)
while ([DateTime]::Now -lt $deadline) {
    try { Write-Host $port.ReadLine() } catch {}
}
$port.Close()
```

### Pasul 5: Actualizare OTA (Over-The-Air)

```powershell
cd "$ROOT\Scripts"
python ota_server.py 192.168.1.102 ..\Binary\SecureOTA_App_signed.bin

# Output așteptat:
# [OK] Firmware update successful! Response: OK:v1.2.0

# Boarding-ul face automat:
# 1. Verificare criptografică
# 2. Scriere în secondary slot
# 3. Copiere secondary → primary
# 4. Reboot
# Durată totală: ~15-20 secunde

# Verificare după OTA:
Start-Sleep -Seconds 25
ping -n 3 192.168.1.102
# Rezultat așteptat: 3 replies, 0% loss
```

---

### Recuperare (dacă board-ul nu pornește)

```powershell
# Dacă board-ul s-a blocat (de ex. secondary slot cu imagine validă):

# 1. Conectare SWD și ștergere secondary header
& $CLI -c port=SWD mode=UR -el $EL -d "$env:TEMP\blank_4k.bin" 0x90020000 -v

# 2. Reset
& $CLI -c port=SWD mode=NORMAL -rst

# 3. Dacă nici asta nu funcționează, re-flash complet:
& $CLI -c port=SWD mode=UR -el $EL -d "$ROOT\Binary\SecureOTA_App_signed.bin" 0x90000000 -v
& $CLI -c port=SWD mode=UR -el $EL -d "$env:TEMP\blank_4k.bin" 0x90020000 -v
& $CLI -c port=SWD mode=NORMAL -rst
```

### Citire Diagnostice (SWD)

```powershell
# Citire primary slot header
& $CLI -c port=SWD mode=NORMAL -el $EL -r32 0x90000000 16

# Citire secondary slot header (trebuie să fie FFFFFFFF)
& $CLI -c port=SWD mode=NORMAL -el $EL -r32 0x90020000 16

# Citire bootloader checkpoint (DTCM)
& $CLI -c port=SWD mode=NORMAL -r32 0x2000FFF0 4

# Citire XSPI diagnostice (AHB SRAM)
& $CLI -c port=SWD mode=NORMAL -r32 0x30007F00 32
```

---

## 10. Formatul Imaginii MCUboot

```
Offset  │ Dimensiune │ Conținut
────────┼────────────┼───────────────────────────────
0x000   │ 4 bytes    │ Magic: 0x96F3B83D
0x004   │ 4 bytes    │ Load Address (0)
0x008   │ 2+2 bytes  │ Header Size (0x0400) + Protected TLV Size
0x00C   │ 4 bytes    │ Image Size (payload)
0x010   │ 4 bytes    │ Flags
0x014   │ 8 bytes    │ Version: major.minor.revision.build
0x020   │ ...        │ Padding până la 0x400
────────┼────────────┼───────────────────────────────
0x400   │ ~103 KB    │ Firmware Payload (cod aplicație)
────────┼────────────┼───────────────────────────────
~0x1A4xx│ variabil   │ TLV Protected:
        │            │   - SHA-256 hash (32 bytes)
        │            │   - ECDSA-P256 signature (72 bytes)
────────┼────────────┼───────────────────────────────
~0x1A6xx│ padding    │ 0xFF până la 128 KB
────────┼────────────┼───────────────────────────────
0x20000 │            │ Sfârșit slot (128 KB total)
```

---

## 11. Output UART de Referință (Ciclu OTA Complet)

```
=============================================
  Secure Supply Chain Boot - OTA Application
  Firmware version: 1.0.0
  NUCLEO-H7S3L8 | Dissertation Project
=============================================
State: Ethernet Initialization ...
[CRYPTO] SHA-256 (HW) + ECDSA-P256 engine ready
[ETH] Link UP 100M FD
[XSPI] Flash ID: C2 81 39
[XSPI] MX25UW25645G ready in SPI mode
[OTA] Firmware update server listening on port 5000
[NET]  DHCP assigned IP: 192.168.1.102

--- (OTA transfer inițiat de pe PC) ---

[OTA] Client connected, waiting for image size...
[OTA] Expecting 131072 bytes, receiving firmware...
[OTA] Progress: 131072 / 131072 bytes (100%)
[OTA] Transfer complete. Verifying image...
[CRYPTO] Image version: 1.2.0
[CRYPTO] SHA-256 hash OK
[CRYPTO] ECDSA-P256 signature VALID
[OTA] Image v1.2.0 VERIFIED - signature check PASSED
[OTA] JEDEC: r1=0 r2=0 ID=C2 81 39 inst=0x5200a000 state=0x2
[OTA] Erasing secondary slot (0x20000, 32 sectors)...
[OTA] All 32 sectors erased
[OTA] Writing 131072 bytes to flash...
[OTA] Flash: 16384 / 131072 bytes
...
[OTA] Flash: 131072 / 131072 bytes
[OTA] Flash write complete
[OTA]  Firmware received. Installing: secondary -> primary...
[OTA] Installing update: secondary(0x20000) -> primary(0x0), 128 KB
[OTA] Reading secondary slot...
[OTA] Read complete
[OTA] Erasing primary slot (32 sectors)...
[OTA] Primary slot erased
[OTA] Writing to primary slot...
[OTA] Primary slot written
[OTA] Verifying...
[OTA] Verification OK
[OTA] Erasing secondary slot...
[OTA] Secondary slot erased
[OTA] *** Update installed successfully! Rebooting... ***

--- (Reboot) ---

=============================================
  Secure Supply Chain Boot - OTA Application
  Firmware version: 1.0.0
  NUCLEO-H7S3L8 | Dissertation Project
=============================================
State: Ethernet Initialization ...
[CRYPTO] SHA-256 (HW) + ECDSA-P256 engine ready
[ETH] Link UP 100M FD
[XSPI] Flash ID: C2 81 39
[XSPI] MX25UW25645G ready in SPI mode
[OTA] Firmware update server listening on port 5000
[NET]  DHCP assigned IP: 192.168.1.102
```

---

## 12. Dependențe Software

| Componentă | Versiune | Rol |
|---|---|---|
| STM32CubeH7RS | 1.2.0 | HAL Drivers + BSP |
| MCUboot | integrat | Bootloader framework |
| LwIP | 2.2.0 | Stack TCP/IP |
| mbed-crypto | 3.1.0 | ECDSA-P256 verificare |
| GCC ARM | 13.3.1 | Compilator |
| CMake | 3.28+ | Build system |
| STM32CubeProgrammer | 2.18+ | Programare/debug SWD |
| Python | 3.x | Scripturi semnare/OTA |

---

## 13. Model Teoretic: Secure Firmware Install cu Firmware Criptat și OBKeys

Această secțiune descrie modelul complet de securitate disponibil pe STM32H7S3L8, inclusiv
criptarea firmware-ului la repaus (encryption at rest) prin MCE (Memory Cipher Engine).
În implementarea noastră, **criptarea este dezactivată** deoarece dispozitivul se află în
**PRODUCT_STATE = OPEN (0x39)**, iar perifericele SAES/AHK nu sunt disponibile în acest
regim. Totuși, arhitectura STM32H7RS suportă complet acest model în producție.

### 13.1 De ce nu avem criptare în implementarea curentă

| Fișier | Macro | Stare | Motiv |
|---|---|---|---|
| `flash_layout.h` | `MCUBOOT_USE_MCE` | `#if 0` — dezactivat | DoEncryption=0, imaginea e plaintext |
| `boot_hal_cfg.h` | `OEMIROT_MCE_PROTECTION` | `#if 0` — dezactivat | SAES/AHK blochează în starea OPEN |

**SAES** (Secure AES) este un coprocesor criptografic care funcționează doar când dispozitivul
este în starea CLOSED sau LOCKED. **AHK** (Application Hardware Key) este o cheie hardware
unică per dispozitiv, derivată din PUF (Physically Unclonable Function), accesibilă doar
prin SAES. În starea OPEN, aceste periferice refuză accesul → MCE nu poate obține cheia
de decriptare → bootloader-ul se blochează dacă `MCUBOOT_USE_MCE` este activat.

### 13.2 Arhitectura completă de securitate STM32H7RS

```
┌─────────────────────────────────────────────────────────────┐
│                   Lanț de Încredere (Chain of Trust)        │
│                                                             │
│  ┌──────────┐    ┌──────────┐    ┌──────────────────────┐   │
│  │  ST ROM  │───>│ OEMiROT  │───>│    Aplicație (FW)    │   │
│  │ (iRoT)   │    │  Boot    │    │  semnat + criptat    │   │
│  └──────────┘    └──────────┘    └──────────────────────┘   │
│       │               │                    │                │
│   Verifică         Verifică            MCE decriptează      │
│   hash OEMiROT     semnătura ECDSA     on-the-fly cu       │
│   din OBKeys       + decriptează       cheie din SAES/AHK  │
│                    header MCUboot                           │
└─────────────────────────────────────────────────────────────┘
```

### 13.3 Componente criptografice

#### Chei existente în infrastructura de provisioning

| Cheie | Fișier | Tip | Rol |
|---|---|---|---|
| Authentication | `Keys/OEMiROT_Authentication.pem` | ECDSA-P256 privată | Semnare firmware (sign) |
| Encryption | `Keys/OEMiROT_Encryption.pem` | ECDSA-P256 privată | Criptare firmware (encrypt) |
| Encryption Pub | `Keys/OEMiROT_Encryption_Pub.pem` | ECDSA-P256 publică | Folosită de imgtool la criptare |
| DA Root | `DA/Keys/key_1_root.pem` | ECDSA-P256 | Rădăcina lanțului de certificate DA |
| DA Intermediate | `DA/Keys/key_2_inter.pem` | ECDSA-P256 | Nivel intermediar certificate DA |
| DA Leaf | `DA/Keys/key_3_leaf.pem` | ECDSA-P256 | Cheie finală pentru Debug Authentication |

#### Memory Cipher Engine (MCE)

MCE este un motor hardware integrat în controlerul XSPI al STM32H7RS:

- **Algoritm**: AES-256 în mod CTR (counter mode)
- **Funcție**: Decriptare transparentă a flash-ului extern la citire (execute-in-place sau load-and-run)
- **Cheie**: Derivată prin SAES din AHK (Application Hardware Key) — unică per cip
- **Configurare**: Regiuni MCE definite prin registre (start address, end address, nonce)
- **Adresă flash**: `0x90000000` — adresa mapată trece prin MCE înainte de a ajunge la CPU

```
Flash extern (criptat)  ──>  XSPI Controller  ──>  MCE (AES-256-CTR)  ──>  CPU (plaintext)
     MX25UW25645G              Port 2                  Cheie din            Date decriptate
                                                       SAES/AHK            în SRAM3
```

### 13.4 Fluxul de Provisioning Complet (Producție)

Fluxul de provisioning ST este orchestrat de `provisioning.bat` și constă din 3 pași majori:

#### Pasul 0: Pregătire — Selectare Product State

```
Utilizatorul alege starea finală:
  OPEN    → fără protecție (doar dezvoltare)
  CLOSED  → protecție completă + Debug Authentication posibil
  LOCKED  → protecție maximă, debug permanent dezactivat
```

#### Pasul 1: Generare OBKeys și Imagini

**1a. Generare OBK-uri cu STM32 Trusted Package Creator (TPC)**

```
STM32TrustedPackageCreator_CLI.exe generează:
  ├── OEMiROT_Config.obk     ← hash cheie publică autentificare + cheie criptare
  ├── OEMiROT_Data.obk       ← date configurare (criptat cu AHK)
  ├── DA_Config.obk           ← configurare Debug Authentication
  └── DA_ConfigLock.obk       ← configurare DA pentru starea LOCKED
```

Fișierul `OEMiROT_Config.xml` definește conținutul OBK-urilor:

```xml
<Info>
    <DoEncryption>0</DoEncryption>    <!-- 0=OPEN, 1=criptat cu AHK -->
    <OBKStart>0xFFD0900</OBKStart>    <!-- Adresa OBKey în memorie -->
    <OBKSize>0x2F0</OBKSize>
</Info>
<File>
    <Name>Authentication key</Name>
    <KeyType>ecdsa-p256</KeyType>
    <Type>Public</Type>              <!-- Se stochează doar cheia publică -->
</File>
<File>
    <Name>Encryption key</Name>
    <KeyType>ecdsa-p256</KeyType>    <!-- Cheie privată pentru decriptare MCE -->
</File>
```

**1b. Generare imagine firmware criptată + semnată**

Definită în `OEMiROT_Code_Image.xml`:

```
imgtool sign \
    -k OEMiROT_Authentication.pem \     # Cheie semnare ECDSA-P256
    -E OEMiROT_Encryption_Pub.pem \     # Cheie publică criptare (ECIES)
    --overwrite-only \                    # Mod overwrite (nu swap)
    -S 0x200000 \                         # Dimensiune slot
    -H 0x400 \                            # Header MCUboot (1024 bytes)
    --pad-header \
    -v 1.0.0 \                            # Versiune firmware
    -s auto \                             # Security counter
    --align 4 \
    rot_app.bin \                         # Input: firmware plaintext
    rot_app_enc_sign.hex                  # Output: criptat + semnat
```

Rezultatul (`rot_app_enc_sign.hex`) conține:
- **Header MCUboot** (0x400 bytes): versiune, dimensiune, flags, hash
- **TLV**: semnătura ECDSA-P256 + cheia de criptare wrapped (ECIES)
- **Payload**: firmware criptat cu AES-CTR, cheie efemeră

#### Pasul 2: Provisioning OBKeys pe dispozitiv

Comanda `-sdp` (Secure Data Programming) scrie datele în zona OBKeys a flash-ului
intern (adresa de bază: `0x0FFD0900`). Aceste date sunt protejate hardware prin
mecanismul HDPL (Hardware Dynamic Protection Level) — accesibile doar bootloader-ului.

Scriptul `obkey_provisioning.bat` programează 3 fișiere OBK, fiecare cu un rol distinct:

```
┌───────────────────────────────────────────────────────────────────────┐
│                                                                       │
│  Comandă 1:  STM32_Programmer_CLI -sdp DA_Config.obk                  │
│  ──────────────────────────────────────────────────                   │
│                                                                       │
│  CE CONȚINE:                                                          │
│    • Cheia publică rădăcină (root) pentru Debug Authentication        │
│      (extrasă din DA/Keys/key_1_root.pem)                            │
│    • Mască de permisiuni pe 128 biți:                                │
│      0x80000000000000000000000000004007                               │
│      (controlează: acces debug, regression, state transitions)       │
│                                                                       │
│  DE CE E NECESAR:                                                     │
│    Când dispozitivul e în starea CLOSED, debug-ul SWD e blocat.      │
│    Singura cale de a-l deschide e prin Debug Authentication (DA).     │
│    DA_Config.obk îi spune MCU-ului: „Această cheie rădăcină e        │
│    de încredere — acceptă certificate semnate cu ea."                 │
│    Fără acest OBK, nimeni nu poate face regression sau debug         │
│    pe un dispozitiv CLOSED → placa devine permanent inaccesibilă.    │
│                                                                       │
│  CINE ÎL FOLOSEȘTE:                                                   │
│    ST ROM (la nivel hardware) — verifică certificatele DA la         │
│    debugauth=1. NU e folosit de OEMiROT_Boot.                       │
│                                                                       │
└───────────────────────────────────────────────────────────────────────┘

┌───────────────────────────────────────────────────────────────────────┐
│                                                                       │
│  Comandă 2:  STM32_Programmer_CLI -sdp OEMiROT_Config.obk            │
│  ──────────────────────────────────────────────────                   │
│                                                                       │
│  CE CONȚINE (structură OBK_Hdpl1Config_t, 192 bytes):                │
│    Offset +0:   SHA256[32]   → hash de integritate al acestui OBK    │
│    Offset +32:  PubKey[91]   → cheia PUBLICĂ ECDSA-P256 pentru       │
│                                VERIFICAREA semnăturilor firmware      │
│                                (extrasă din OEMiROT_Authentication.pem)│
│    Offset +123: EncKey[70]   → cheia PRIVATĂ ECDSA-P256 pentru       │
│                                DECRIPTAREA firmware-ului (ECIES)      │
│                                (extrasă din OEMiROT_Encryption.pem)  │
│    Offset +193: Reserved[31] → padding de aliniere                   │
│                                                                       │
│  DE CE E NECESAR:                                                     │
│    Acesta e cel mai important OBK. Conține CHEILE pe care             │
│    bootloader-ul le folosește pentru a decide dacă firmware-ul        │
│    e autentic (semnat corect) și pentru a-l decripta (în starea      │
│    CLOSED, cu MCE activ).                                            │
│                                                                       │
│    Fără acest OBK:                                                   │
│      → Bootloader-ul nu are cheie publică → nu poate verifica        │
│        niciun firmware → placa nu boot-ează niciodată                │
│                                                                       │
│  CINE ÎL FOLOSEȘTE:                                                   │
│    OEMiROT_Boot (bootloader-ul MCUboot) — la fiecare boot:          │
│      bootutil_keys[0].key = OBK_Hdpl1Cfg.Hdpl3AuthenticationPubKey  │
│      bootutil_enc_key.key = OBK_Hdpl1Cfg.Hdpl3EncryptionPrivKey     │
│                                                                       │
│  LEGĂTURA CU FIRMWARE-UL SEMNAT:                                     │
│    Firmware-ul semnat conține un TLV: KEYHASH = SHA256(cheie_publică)│
│    Bootloader-ul calculează SHA256(PubKey din OBK) și le compară.    │
│    Dacă sunt egale → cheia e corectă → verifică semnătura ECDSA.    │
│                                                                       │
└───────────────────────────────────────────────────────────────────────┘

┌───────────────────────────────────────────────────────────────────────┐
│                                                                       │
│  Comandă 3:  STM32_Programmer_CLI -sdp OEMiROT_Data.obk              │
│  ──────────────────────────────────────────────────                   │
│                                                                       │
│  CE CONȚINE (structură OBK_Hdpl1Data_t, 2 × 128 bytes = dual area): │
│    Area A (offset +0):                                               │
│      SHA256[32]       → hash de integritate al acestei zone          │
│      CodeSHA256Ref[32]→ hash-ul firmware-ului curent (opțional,      │
│                         folosit de MCUBOOT_USE_HASH_REF pentru       │
│                         a sări peste verificarea completă la boot)   │
│      CodeVersion[4]   → contorul de versiune firmware (anti-rollback)│
│      CodePrevious[4]  → versiunea anterioară (pentru validare swap)  │
│      Reserved[24]     → padding                                      │
│    Area B: identică cu Area A (copie de siguranță)                   │
│                                                                       │
│  DE CE E NECESAR:                                                     │
│    Stochează metadatele firmware-ului care trebuie să persiste        │
│    între reboot-uri:                                                 │
│    1. Anti-rollback: CodeVersion crește la fiecare update.           │
│       Bootloader-ul refuză firmware cu versiune mai mică.            │
│    2. Boot rapid (opțional): Dacă hash-ul din HASH_REF se           │
│       potrivește cu cel calculat, se sare peste verificarea ECDSA    │
│       completă → boot mai rapid.                                    │
│    3. Dual area: permite actualizări atomice (Area A activă,        │
│       Area B se scrie, apoi se comută).                              │
│                                                                       │
│    Variante:                                                         │
│    • OEMiROT_Data.obk       → pentru H7S (criptat cu AHK)          │
│    • OEMiROT_Data_OPEN.obk  → pentru H7R sau starea OPEN (necriptat)│
│                                                                       │
│  CINE ÎL FOLOSEȘTE:                                                   │
│    OEMiROT_Boot — la boot citește ambele zone, alege cea cu          │
│    CodeVersion mai mare. Dacă HASH_REF e activat, compară hash-ul   │
│    firmware-ului cu cel salvat pentru a decide dacă trebuie          │
│    reverificată semnătura complet sau nu.                            │
│                                                                       │
└───────────────────────────────────────────────────────────────────────┘
```

Rezumat vizual al celor 3 OBK-uri:

```
              Flash Intern — Zona OBKeys (0x0FFD0900)
    ┌──────────────────────────────────────────────────┐
    │                                                  │
    │  DA_Config.obk                                   │
    │  ├── Root Key DA (cheie publică)                 │  ← Pentru Debug Auth
    │  └── Permisiuni debug (128 biți)                 │     (folosit de ST ROM)
    │                                                  │
    │  OEMiROT_Config.obk                              │
    │  ├── Cheie publică ECDSA-P256 (91 bytes)         │  ← Bootloader verifică
    │  │   = CHEIA care decide dacă FW e valid         │     semnătura FW cu asta
    │  └── Cheie privată criptare ECIES (70 bytes)     │  ← MCE decriptează FW
    │                                                  │     (doar în CLOSED)
    │  OEMiROT_Data.obk                                │
    │  ├── Area A:                                     │  ← Anti-rollback +
    │  │   CodeVersion + CodeSHA256Ref                 │     boot rapid
    │  └── Area B: (copie de siguranță)                │
    │                                                  │
    └──────────────────────────────────────────────────┘
```

#### Pasul 3: Programare Flash + Tranziție Product State

```batch
:: Programare bootloader în flash intern
STM32_Programmer_CLI -c port=SWD -d OEMiROT_Boot.bin 0x08000000 -v

:: Configurare protecții: WRP (Write Protection) + HDP (Hide Protection)
STM32_Programmer_CLI -c port=SWD -ob WRPS0=0 HDP_AREA_START=1 HDP_AREA_END=0

:: Programare aplicație criptată în flash extern
STM32_Programmer_CLI -c port=COM3 br=921600 -el <loader> \
    -d rot_app_enc_sign.hex --verify

:: Tranziție Product State: OPEN → PROVISIONING → CLOSED
STM32_Programmer_CLI -c port=SWD -psrss 0x17    # → PROVISIONING
:: ... provisioning OBKeys ...
STM32_Programmer_CLI -c port=SWD -psrss 0x72    # → CLOSED
```

### 13.5 Tranziții Product State

```
    ┌────────┐      ┌───────────────┐      ┌────────┐      ┌────────┐
    │  OPEN  │─────>│ PROVISIONING  │─────>│ CLOSED │─────>│ LOCKED │
    │ (0x39) │      │    (0x17)     │      │ (0x72) │      │ (0x5C) │
    └────────┘      └───────────────┘      └────────┘      └────────┘
         │                                      │
         │          ⚠ IREVERSIBIL               │  Regression via DA
         └──────────────────────────────────────┘  (certificate/password)
                    NU se poate reveni              → resetează la OPEN
                    direct din LOCKED
```

| Stare | Cod | Debug | SAES/AHK | MCE | OBKeys |
|---|---|---|---|---|---|
| OPEN | 0x39 | Complet deschis | ❌ Indisponibil | ❌ Nu funcționează | Parțial (fără criptare) |
| PROVISIONING | 0x17 | Limitat | ✅ Activ | ❌ Încă nu | Se programează |
| CLOSED | 0x72 | Prin DA (certificate) | ✅ Activ | ✅ Funcțional | ✅ Protejat |
| LOCKED | 0x5C | Permanent dezactivat | ✅ Activ | ✅ Funcțional | ✅ Protejat |

### 13.6 Scenariul Teoretic: SD Card cu Firmware Criptat

Într-un scenariu de producție cu secure supply chain complet, procesul ar fi:

#### Pe stația de lucru (PC / server de build):

```
1. Compilare firmware → rot_app.bin (plaintext)
2. Semnare + criptare cu imgtool:
     imgtool sign -k Authentication.pem -E Encryption_Pub.pem ...
     → rot_app_enc_sign.hex (criptat + semnat)
3. Generare OBK-uri cu TPC:
     → OEMiROT_Config.obk (conține hash cheie publică + cheie criptare)
     → OEMiROT_Data.obk (date configurare criptate)
     → DA_Config.obk (configurare Debug Authentication)
4. Copiere pe SD card / USB drive:
     SD_CARD/
     ├── OEMiROT_Boot.bin              # Bootloader (plaintext, protejat de WRP+HDP)
     ├── rot_app_enc_sign.hex          # Firmware criptat + semnat
     ├── OEMiROT_Config.obk            # Chei: publică (verificare FW) + privată (decriptare FW)
     ├── OEMiROT_Data.obk              # Metadate: versiune FW + hash referință (anti-rollback)
     └── DA_Config.obk                 # Debug Auth: cheie rădăcină + permisiuni debug
```

#### Pe linia de producție (programator SWD):

```
1. Conectare ST-Link la placa target
2. Regression dacă e necesar (DA/regression.bat)
3. Programare OBKeys (fiecare cu rol distinct):
     STM32_Programmer_CLI -sdp OEMiROT_Config.obk   ← cheile bootloader-ului
     STM32_Programmer_CLI -sdp OEMiROT_Data.obk      ← anti-rollback + hash ref
     STM32_Programmer_CLI -sdp DA_Config.obk          ← debug authentication
4. Programare bootloader + aplicație:
     STM32_Programmer_CLI -d OEMiROT_Boot.bin 0x08000000
     STM32_Programmer_CLI -el <loader> -d rot_app_enc_sign.hex
5. Configurare protecții OB:
     WRP (Write Protect) pe sectoarele bootloader
     HDP (Hide Protect) pe codul bootloader
6. Tranziție product state:
     -psrss 0x17  → PROVISIONING (programare OBKeys)
     -psrss 0x72  → CLOSED (producție cu DA)
     sau -psrss 0x5C → LOCKED (fără debug, permanent)
```

#### La runtime (boot flow cu criptare):

```
1. Reset → ST ROM verifică integritatea OEMiROT din OBKeys
2. OEMiROT pornește, SAES inițializează AHK
3. MCE se configurează cu cheia din SAES/AHK:
     - Regiune: 0x90000000 — 0x90020000 (primary slot)
     - Mod: AES-256-CTR cu nonce din header MCUboot
4. OEMiROT citește header-ul MCUboot din flash extern
     → MCE decriptează transparent la citire
5. Verifică semnătura ECDSA-P256 pe imaginea decriptată
6. Dacă LOAD_AND_RUN_INT_RAM:
     - Copiază imagine decriptată din flash → SRAM3 (0x24040000)
     - Configurează MPU pentru execuție din SRAM3
7. Salt la aplicație (MSP + Reset_Handler)
```

### 13.7 Comparație: Implementare Curentă vs. Model Producție

| Aspect | Implementare Curentă | Model Producție (Teoretic) |
|---|---|---|
| **Product State** | OPEN (0x39) | CLOSED (0x72) sau LOCKED (0x5C) |
| **Semnare firmware** | ✅ ECDSA-P256 | ✅ ECDSA-P256 |
| **Criptare firmware** | ❌ Plaintext | ✅ AES-256-CTR via MCE |
| **MCE** | Dezactivat | Activ (decriptare transparentă) |
| **SAES/AHK** | Indisponibil | Activ (cheie hardware unică) |
| **OBKeys** | Parțial (fără criptare) | Complet (criptate cu AHK) |
| **Debug** | SWD deschis | DA cu certificate sau parolă |
| **WRP** | Configurat | Configurat + protejat de product state |
| **HDP** | Configurat | Configurat + ascunde codul bootloader |
| **Actualizare OTA** | TCP → verify → flash | TCP → verify → flash (imagine criptată) |
| **Protecție IP** | Cod vizibil în flash | Cod criptat, cheie accesibilă doar de MCE |

### 13.8 Actualizare OTA cu Firmware Criptat (Scenariul Complet)

Într-un sistem cu MCE activat, fluxul OTA ar fi:

```
                        PC (build server)
                              │
                    ┌─────────▼──────────┐
                    │  imgtool sign -E   │
                    │  (semnare+criptare)│
                    └─────────┬──────────┘
                              │ rot_app_enc_sign.bin
                              │ (criptat + semnat)
                    ┌─────────▼──────────┐
                    │   ota_server.py    │
                    │   TCP port 5000    │
                    └─────────┬──────────┘
                              │ Ethernet
                    ┌─────────▼──────────┐
                    │   SecureOTA_App    │
                    │   pe STM32H7S3L8  │
                    └─────────┬──────────┘
                              │
              ┌───────────────▼───────────────┐
              │  1. Recepție TCP (128 KB)      │
              │  2. Verificare header MCUboot  │
              │  3. Verificare semnătură ECDSA │
              │  4. Scriere în secondary slot  │
              │     (0x90020000) — CRIPTAT     │
              │  5. ota_install_update():      │
              │     secondary → primary        │
              │     (copiere bloc criptat)      │
              │  6. Reboot                     │
              │  7. OEMiROT + MCE decriptează  │
              │     la boot din primary slot   │
              └───────────────────────────────┘
```

**Diferența cheie**: Firmware-ul rămâne criptat pe tot parcursul: în tranzit (TCP),
pe flash (at rest), și este decriptat doar de MCE la execuție. Cheia de criptare nu
este niciodată expusă software-ului — este accesibilă doar hardware-ului MCE prin SAES/AHK.

### 13.9 Infrastructura de Debug Authentication (DA)

Debug Authentication permite accesul controlat la debug chiar și în starea CLOSED:

```
Ierarhie de certificate DA (3 nivele):
  ├── key_1_root.pem          # Cheie rădăcină (offline, în seif)
  │   └── key_2_inter.pem     # Cheie intermediară
  │       └── key_3_leaf.pem  # Cheie frunză (folosită la autentificare)
  │
  └── cert_leaf_chain.b64     # Lanț complet de certificate (Base64)
```

**Fluxul de Debug Authentication:**

```
1. Programator trimite: debugauth=2 (discovery)
   → Dispozitivul răspunde cu challenge
2. Programator semnează challenge cu key_3_leaf.pem
3. Programator trimite: debugauth=1 + cert_leaf_chain.b64
   → Dispozitivul verifică lanțul de certificate
   → Dacă valid: deschide debug / execută regression
```

**Regression** (revenire la OPEN):
- Șterge flash-ul complet (inclusiv OBKeys în unele cazuri)
- Resetează product state la OPEN
- Folosit doar pentru re-provisioning sau recuperare

### 13.10 Concluzii Model Teoretic

Arhitectura STM32H7RS oferă un model complet de secure supply chain:

1. **Integritate** — garantată prin semnare ECDSA-P256 (implementat ✅)
2. **Confidențialitate** — garantată prin criptare AES-256-CTR via MCE (teoretic, necesită CLOSED)
3. **Autenticitate** — garantată prin verificare lanț de certificate (implementat parțial)
4. **Non-repudiere** — cheia privată de semnare rămâne la producător
5. **Protecție IP** — codul sursă nu este niciodată expus pe flash în clar (necesită MCE)
6. **Rezistență la tamper** — tamper intern/extern detectează manipulare fizică
7. **Actualizare securizată** — OTA cu firmware criptat + semnat, verificat înainte de instalare

**Limitarea implementării curente**: Dispozitivul în starea OPEN nu poate activa MCE/SAES,
deci firmware-ul este stocat în clar pe flash-ul extern. Semnătura ECDSA asigură totuși
integritatea și autenticitatea, prevenind execuția de cod neautorizat. Pentru un produs
comercial, tranziția la CLOSED sau LOCKED ar completa modelul de securitate.

---

## 14. Simularea HSM — Demonstrație Practică

Deși dispozitivul se află în starea OPEN și nu poate folosi MCE pentru decriptare la runtime,
pipeline-ul complet de semnare + criptare a fost implementat prin intermediul unui
**HSM Simulator** — un modul Python care encapsulează managementul cheilor și operațiile
criptografice, simulând comportamentul unui Hardware Security Module real.

### 14.1 Fișiere create

| Fișier | Rol |
|---|---|
| `Scripts/hsm_simulator.py` | Modul HSM — încarcă cheile, semnează și criptează firmware |
| `Scripts/provisioning_demo.py` | Demo complet de provisioning în 8 pași |

### 14.2 Utilizare

```bash
# Demo only — generează ambele imagini, fără programare
python Scripts/provisioning_demo.py --demo-only

# Cu programare reală (plasează imaginea plaintext pe board)
python Scripts/provisioning_demo.py --flash
```

### 14.3 Output-ul demo-ului

Scriptul generează 3 fișiere în directorul `Binary/`:

| Fișier | Dimensiune | Descriere |
|---|---|---|
| `SecureOTA_App_signed.bin` | 131072 bytes | Semnat ECDSA, plaintext — **flashat pe board** |
| `SecureOTA_App_enc_sign.bin` | 131072 bytes | Semnat ECDSA + criptat AES-CTR — **demo producție** |
| `hsm_audit_log.json` | ~1.2 KB | Jurnal de audit al operațiilor HSM |

### 14.4 Diferențe vizibile între imagini

```
Header MCUboot:
  Plaintext:  Flags = 0x00000000 (PLAINTEXT)
  Encrypted:  Flags = 0x00000004 (ENCRYPTED)

Payload la offset 0x400 (primii 16 bytes):
  Plaintext:  00 00 01 20 99 04 05 24 B5 25 04 24 B7 25 04 24  (vector table MSP+Reset)
  Encrypted:  1D DE 03 CC 01 B2 25 58 CB 01 FF B7 D1 7D D8 F8  (date criptate AES-CTR)
```

Imaginile au aceeași dimensiune (131072 bytes) dar conținut complet diferit.
Imaginea criptată conține în TLV-urile MCUboot cheia efemeră ECIES (wrapped), astfel
încât doar MCE-ul cu acces la cheia privată din SAES/AHK poate decripta payload-ul.

### 14.5 Fluxul HSM Simulator

```python
from hsm_simulator import HSMSimulator

hsm = HSMSimulator()           # Inițializare
hsm.initialize()                # Încărcare chei ECDSA-P256

# Operații disponibile:
hsm.sign_firmware(in, out)                   # Doar semnare (OPEN state)
hsm.encrypt_and_sign_firmware(in, out)       # Semnare + criptare (producție)
hsm.sign_and_encrypt_firmware(in, s, e)      # Ambele într-un singur apel

hsm.save_audit_log('audit.json')             # Export jurnal de audit
```

Într-un mediu de producție real, `HSMSimulator` ar fi înlocuit cu un driver
pentru un HSM fizic (ex: Thales Luna, AWS CloudHSM, sau un smartcard PKCS#11),
iar cheile private nu ar părăsi niciodată modulul hardware.

---

## 15. Cheile Criptografice — Explicație Completă

Această secțiune explică **tot** ce se întâmplă cu cheile: unde se află, cine le creează,
cum ajung pe placa STM32, cum verifică bootloader-ul firmware-ul, și cum verifică
aplicația firmware-ul primit prin OTA.

### 15.1 Diagrama Completă — De la Dezvoltator la Execuție

```
╔══════════════════════════════════════════════════════════════════════════════╗
║                    PC DEZVOLTATOR (offline, securizat)                      ║
║                                                                            ║
║  ┌─────────────────────────────────────────────────────────────────────┐    ║
║  │  OEMiROT_Authentication.pem                                        │    ║
║  │  ─────────────────────────                                         │    ║
║  │  Conține AMBELE chei:                                              │    ║
║  │    • Cheia PRIVATĂ (secretă, nu părăsește PC-ul)                   │    ║
║  │    • Cheia PUBLICĂ (se distribuie pe dispozitiv)                    │    ║
║  │                                                                    │    ║
║  │  Tip: ECDSA P-256 (curba eliptică secp256r1)                       │    ║
║  │  Locație: ROT_Provisioning/OEMiROT/Keys/                          │    ║
║  └────────┬────────────────────────────────┬──────────────────────────┘    ║
║           │                                │                               ║
║     CHEIA PRIVATĂ                    CHEIA PUBLICĂ                         ║
║     (semnează FW)                    (verifică semnătura)                  ║
║           │                                │                               ║
║           ▼                                ▼                               ║
║  ┌─────────────────┐            ┌──────────────────────┐                   ║
║  │   do_sign.py    │            │  STM32 Trusted       │                   ║
║  │   (imgtool)     │            │  Package Creator     │                   ║
║  │                 │            │  (TPC)               │                   ║
║  │ Input:          │            │                      │                   ║
║  │  SecureOTA.bin  │            │ Input:               │                   ║
║  │  + cheie privată│            │  OEMiROT_Config.xml  │                   ║
║  │                 │            │  + cheia publică      │                   ║
║  │ Output:         │            │                      │                   ║
║  │  FW_signed.bin  │            │ Output:              │                   ║
║  │  (semnat ECDSA) │            │  OEMiROT_Config.obk  │                   ║
║  └────────┬────────┘            │  (hash cheie publică)│                   ║
║           │                     └──────────┬───────────┘                   ║
║           │                                │                               ║
╚═══════════╪════════════════════════════════╪═══════════════════════════════╝
            │                                │
            │  Se programează                │  Se programează
            │  prin SWD/OTA                  │  prin SWD (-sdp)
            │  pe flash extern               │  în zona OBKeys
            ▼                                ▼
╔══════════════════════════════════════════════════════════════════════════════╗
║                      PLACA STM32H7S3L8 (MCU)                               ║
║                                                                            ║
║  ┌──────────────────────────────┐  ┌──────────────────────────────────┐    ║
║  │   Flash Extern (XSPI)       │  │   OBKeys (Flash Intern Protejat) │    ║
║  │   MX25UW25645G              │  │   Adresa: 0x0FFD0900             │    ║
║  │                              │  │                                  │    ║
║  │   0x90000000: Primary Slot   │  │   OBK_Hdpl1Config_t:            │    ║
║  │   ┌────────────────────────┐ │  │   ┌──────────────────────────┐  │    ║
║  │   │ MCUboot Header (1KB)  │ │  │   │ SHA256[32]    (integritate)│  │    ║
║  │   │  Magic: 0x96F3B83D    │ │  │   │ PubKey[91]   ← CHEIA     │  │    ║
║  │   │  Version: 1.2.0       │ │  │   │               PUBLICĂ     │  │    ║
║  │   │  Image Size            │ │  │   │               ECDSA-P256  │  │    ║
║  │   │  Flags: 0x00 (plain)  │ │  │   │ EncKey[70]   (criptare)   │  │    ║
║  │   ├────────────────────────┤ │  │   │ Reserved[31]              │  │    ║
║  │   │ Firmware (payload)     │ │  │   └──────────────────────────┘  │    ║
║  │   │ (cod aplicație)        │ │  │                                  │    ║
║  │   ├────────────────────────┤ │  │   Acces: doar bootloader-ul     │    ║
║  │   │ TLV Area:              │ │  │   (protejat de HDPL)            │    ║
║  │   │  KEYHASH  (32 bytes)   │ │  │                                  │    ║
║  │   │  SHA256   (32 bytes)   │ │  └──────────────────────────────────┘    ║
║  │   │  ECDSA256 (~68 bytes)  │ │                                          ║
║  │   └────────────────────────┘ │                                          ║
║  │                              │                                          ║
║  │   0x90020000: Secondary Slot │                                          ║
║  │   (OTA upload destination)   │                                          ║
║  └──────────────────────────────┘                                          ║
║                                                                            ║
║  ┌──────────────────────────────┐  ┌──────────────────────────────────┐    ║
║  │   Flash Intern (64KB)        │  │   crypto_verify.c (aplicație)    │    ║
║  │   0x08000000: OEMiROT_Boot   │  │   Conține cheia publică          │    ║
║  │   (bootloader semnat)        │  │   hardcoded în cod (X,Y)         │    ║
║  │                              │  │   pentru verificare OTA           │    ║
║  └──────────────────────────────┘  └──────────────────────────────────┘    ║
║                                                                            ║
╚══════════════════════════════════════════════════════════════════════════════╝
```

### 15.2 Ce conține fișierul PEM (cheia sursă)

Fișierul `OEMiROT_Authentication.pem` este o cheie ECDSA pe curba P-256:

```
Cheie PRIVATĂ (256 biți = 32 bytes):
  ── Un număr aleator foarte mare ──
  Se folosește DOAR pe PC pentru a SEMNA firmware-ul.
  NU se pune NICIODATĂ pe placa STM32.
  Dacă cineva fură această cheie, poate semna firmware malițios.

Cheie PUBLICĂ (punct pe curba eliptică, 2 coordonate X,Y):
  X = EB 8F 0E D7 62 B8 97 DE 46 1C AA 25 B3 E9 02 8A
      F1 0A 3B 86 2B C7 DF 8E D3 72 E6 6C E5 C6 9A BA
  Y = 51 8E 32 4E B2 DD FB AC EB 71 AF 9F 0C FF 2B AF
      24 72 56 92 EA C4 14 B2 3B C6 0B ED A5 25 7B 5D
  Se pune pe placa STM32 (în OBKeys + în codul aplicației).
  Oricine o poate avea — nu e secretă.
```

**Analogie simplă**:
- Cheia privată = **sigiliul personal** (doar tu îl ai)
- Cheia publică = **amprenta sigiliului** (toți o pot verifica)
- Semnarea = **aplici sigiliul pe firmware**
- Verificarea = **compari amprenta sigiliului cu cea cunoscută**

### 15.3 Cum ajunge cheia publică pe placa STM32

Cheia publică ajunge pe placă pe **două căi diferite**, pentru **două verificări diferite**:

```
OEMiROT_Authentication.pem
         │
         ├───────────────────────────────────────────────┐
         │                                               │
    Calea 1: OBKeys                                 Calea 2: Cod sursă
    (pentru BOOTLOADER)                             (pentru APLICAȚIE OTA)
         │                                               │
         ▼                                               ▼
    TPC generează                                   Dezvoltatorul copiază
    OEMiROT_Config.obk                              coordonatele X,Y
    cu hash(cheie publică)                          în crypto_verify.c
         │                                               │
         ▼                                               ▼
    STM32_Programmer_CLI                            Se compilează în
    -sdp OEMiROT_Config.obk                         SecureOTA_App.bin
    scrie în OBKeys                                  care ajunge pe flash
    la 0x0FFD0900                                    la 0x90000400+
         │                                               │
         ▼                                               ▼
    Bootloader-ul citește                           Aplicația citește
    din OBKeys la boot                              din RAM la OTA
    → verifică FW la pornire                        → verifică FW primit TCP
```

### 15.4 Ce se întâmplă la SEMNARE (pe PC)

Când rulezi `do_sign.py` (sau `hsm_simulator.py`), se întâmplă asta:

```
                    do_sign.py (pe PC)
                         │
          ┌──────────────┼──────────────┐
          │              │              │
          ▼              ▼              ▼
    ┌───────────┐  ┌───────────┐  ┌───────────┐
    │ Pas 1:    │  │ Pas 2:    │  │ Pas 3:    │
    │ Calcul    │  │ Semnare   │  │ Asamblare │
    │ SHA-256   │  │ ECDSA     │  │ imagine   │
    └─────┬─────┘  └─────┬─────┘  └─────┬─────┘
          │              │              │
          ▼              ▼              ▼

Pas 1: SHA-256 (hash)
  Input:  MCUboot_Header (1024 bytes) + Firmware_Payload (105172 bytes)
  Output: hash[32] = un „rezumat" unic al firmware-ului
          (dacă se schimbă 1 bit din firmware, hash-ul e complet diferit)

Pas 2: ECDSA Sign (semnare cu cheie privată)
  Input:  hash[32] + cheia_privată
  Output: semnătura[~68 bytes] = (r, s) — două numere mari
          (doar cine are cheia PRIVATĂ poate genera această semnătură)
          (oricine cu cheia PUBLICĂ poate VERIFICA semnătura)

Pas 3: Asamblare imagine finală
  ┌─────────────────────────────────┐
  │ Header MCUboot (1024 bytes)     │  ← Magic, versiune, dimensiune
  ├─────────────────────────────────┤
  │ Firmware payload (105172 bytes) │  ← Codul aplicației
  ├─────────────────────────────────┤
  │ TLV: KEYHASH (32 bytes)         │  ← SHA256(cheie_publică)
  │      = „amprentă" a cheii       │     Bootloader-ul compară cu OBK
  ├─────────────────────────────────┤
  │ TLV: SHA256 (32 bytes)          │  ← Hash-ul firmware-ului
  │      = „rezumat" al codului     │     Se recompută și se compară
  ├─────────────────────────────────┤
  │ TLV: ECDSA256 (~68 bytes)       │  ← Semnătura digitală
  │      = „sigiliul producătorului"│     Se verifică cu cheia publică
  ├─────────────────────────────────┤
  │ Padding (la 131072 bytes total) │  ← 0xFF fill la slot_size
  └─────────────────────────────────┘
```

### 15.5 Ce se întâmplă la VERIFICARE de către BOOTLOADER (la boot)

La fiecare pornire a plăcii, bootloader-ul OEMiROT face **5 verificări** înainte de a
permite execuția firmware-ului:

```
  RESET placa STM32
       │
       ▼
  ┌──────────────────────────────────────────────────────────────────┐
  │  OEMiROT Bootloader (flash intern 0x08000000)                    │
  │                                                                  │
  │  Verificare 1: MAGIC                                             │
  │  ─────────────                                                   │
  │  Citește primii 4 bytes de la 0x90000000 (primary slot)          │
  │  Compară cu 0x96F3B83D (magic MCUboot)                           │
  │  ✗ Nu e magic valid → NU PORNEȘTE, rămâne în bootloader          │
  │  ✓ Magic OK → continuă                                          │
  │       │                                                          │
  │       ▼                                                          │
  │  Verificare 2: INTEGRITATE (SHA-256)                             │
  │  ───────────────────────────────────                             │
  │  Recalculează SHA-256 peste header + payload din flash           │
  │  Compară hash-ul calculat cu cel din TLV (IMAGE_TLV_SHA256)      │
  │                                                                  │
  │  hash_calculat = SHA256(bytes de la 0x90000000..0x9001A4D4)      │
  │  hash_din_TLV  = citit din zona TLV a imaginii                   │
  │                                                                  │
  │  ✗ hash ≠ TLV → Firmware-ul CORUPT, NU PORNEȘTE                  │
  │  ✓ hash = TLV → Firmware-ul intact, dar cine l-a pus acolo?     │
  │       │                                                          │
  │       ▼                                                          │
  │  Verificare 3: IDENTITATE CHEIE (KEYHASH)                        │
  │  ────────────────────────────────────────                        │
  │  Citește KEYHASH din TLV-ul imaginii (32 bytes)                  │
  │  Citește cheia publică din OBKeys (91 bytes de la 0x0FFD0900)    │
  │  Calculează SHA256(cheie_publică_din_OBK)                        │
  │  Compară cele două hash-uri:                                     │
  │                                                                  │
  │  SHA256(OBK_pubkey) == KEYHASH_din_imagine ?                     │
  │                                                                  │
  │  ✗ Nu se potrivesc → Firmware-ul semnat cu ALTĂ cheie, REFUZAT   │
  │    (atacator a încercat să înlocuiască firmware-ul cu altul       │
  │     semnat cu propria cheie)                                     │
  │  ✓ Se potrivesc → OK, firmware-ul pretinde că e semnat cu        │
  │    cheia noastră, dar trebuie să verificăm semnătura             │
  │       │                                                          │
  │       ▼                                                          │
  │  Verificare 4: AUTENTICITATE (ECDSA-P256)                        │
  │  ────────────────────────────────────────                        │
  │  Citește semnătura din TLV (IMAGE_TLV_ECDSA256, ~68 bytes)      │
  │  Decodează din ASN.1 DER în (r, s) — două numere pe 32 bytes    │
  │  Citește cheia publică din OBKeys (coordonate X, Y)              │
  │                                                                  │
  │  Execută algoritmul ECDSA Verify:                                │
  │    w  = s⁻¹ mod n                                                │
  │    u1 = (hash × w) mod n                                         │
  │    u2 = (r × w) mod n                                            │
  │    P  = u1×G + u2×Q        (operație pe curba eliptică)          │
  │    v  = P.x mod n                                                │
  │                                                                  │
  │    Unde: G = punctul generator al curbei P-256                   │
  │          Q = cheia publică (X,Y) din OBKeys                      │
  │          n = ordinul curbei P-256                                 │
  │                                                                  │
  │  v == r ?                                                        │
  │                                                                  │
  │  ✗ v ≠ r → Semnătura INVALIDĂ. Firmware-ul NU a fost semnat      │
  │    cu cheia privată corespunzătoare. REFUZAT.                    │
  │  ✓ v = r → Semnătura VALIDĂ! Firmware-ul e autentic.             │
  │       │                                                          │
  │       ▼                                                          │
  │  Verificare 5: DOUBLE-CHECK (anti-fault-injection)               │
  │  ─────────────────────────────────────────────                   │
  │  Așteaptă un delay aleator (anti-timing)                         │
  │  Re-verifică: ImageValidStatus[0] == IMAGE_VALID ?               │
  │                                                                  │
  │  ✗ Status schimbat → Atac detectat (fault injection), STOP       │
  │  ✓ Status valid →                                                │
  │       │                                                          │
  │       ▼                                                          │
  │  SALT LA APLICAȚIE                                               │
  │  Copiază firmware din 0x90000000 → SRAM3 (0x24040000)            │
  │  Setează MSP = primul word din imagine                            │
  │  Jump la Reset_Handler = al doilea word din imagine               │
  │  ══════════════════════════════════════════                       │
  │  Aplicația rulează acum din SRAM3                                │
  └──────────────────────────────────────────────────────────────────┘
```

### 15.6 Ce se întâmplă la VERIFICARE OTA (în aplicație)

Când cineva trimite firmware nou prin TCP (OTA), aplicația îl verifică **înainte** de
a-l scrie pe flash. Folosește aceeași logică ca bootloader-ul, dar cu cheia publică
hardcoded în cod:

```
  ota_server.py (PC) ──────TCP port 5000──────> SecureOTA_App (STM32)
       │                                              │
       │  Trimite: SecureOTA_App_signed.bin            │
       │  (131072 bytes prin TCP)                      │
       │                                              ▼
       │                                   ┌──────────────────────┐
       │                                   │ crypto_verify_image()│
       │                                   │                      │
       │                                   │ 1. Verifică magic    │
       │                                   │    0x96F3B83D ✓      │
       │                                   │                      │
       │                                   │ 2. Calcul SHA-256    │
       │                                   │    hash = SHA256(    │
       │                                   │      header+payload) │
       │                                   │    (folosește HW     │
       │                                   │     HASH periph.)    │
       │                                   │                      │
       │                                   │ 3. Compară hash cu   │
       │                                   │    TLV SHA256 ✓      │
       │                                   │                      │
       │                                   │ 4. Verifică ECDSA    │
       │                                   │    cu cheia publică   │
       │                                   │    din cod:           │
       │                                   │    X = EB 8F 0E D7...│
       │                                   │    Y = 51 8E 32 4E...│
       │                                   │    (aceeași cheie ca  │
       │                                   │     în OBKeys)        │
       │                                   │                      │
       │                                   │ ✓ VALID → scrie pe   │
       │                                   │   flash (secondary)  │
       │                                   │ ✗ INVALID → refuză   │
       │                                   └──────────────────────┘
```

### 15.7 Unde se află fiecare cheie — Inventar complet

```
CHEIA PRIVATĂ de semnare (NU e pe placa STM32!):
┌─────────────────────────────────────────────────────────────────┐
│ Locație: PC → ROT_Provisioning/OEMiROT/Keys/                   │
│          OEMiROT_Authentication.pem                             │
│ Cine o folosește: do_sign.py / hsm_simulator.py (pe PC)         │
│ La ce servește: semnează firmware-ul înainte de flash/OTA       │
│ Securitate: SECRETĂ — se pierde → nimeni nu mai poate semna     │
│             Se fură → atacatorul poate semna firmware malițios   │
└─────────────────────────────────────────────────────────────────┘

CHEIA PUBLICĂ în OBKeys (pe placa STM32, citită de bootloader):
┌─────────────────────────────────────────────────────────────────┐
│ Locație: OBKeys flash intern → 0x0FFD0900 + offset             │
│          (stocată ca 91 bytes: ASN.1 + X[32] + Y[32])          │
│ Cum a ajuns acolo: programată cu STM32_Programmer_CLI -sdp      │
│                    OEMiROT_Config.obk                          │
│ Cine o folosește: OEMiROT bootloader la fiecare boot            │
│ La ce servește: verifică semnătura ECDSA a firmware-ului        │
│ Securitate: PUBLICĂ — nu e secret, poate fi citită de oricine  │
│             Protejată hardware: HDPL previne suprascrierea      │
└─────────────────────────────────────────────────────────────────┘

CHEIA PUBLICĂ în cod (pe placa STM32, citită de aplicație):
┌─────────────────────────────────────────────────────────────────┐
│ Locație: crypto_verify.c → vectorii pubkey_x[] și pubkey_y[]   │
│          Compilată în firmware → rulează din SRAM3              │
│ Cum a ajuns acolo: dezvoltatorul a copiat X,Y din PEM           │
│ Cine o folosește: SecureOTA_App la recepție OTA                 │
│ La ce servește: verifică firmware-ul primit prin TCP            │
│ Securitate: PUBLICĂ — inclusă în firmware-ul semnat             │
│             Dacă cineva o schimbă, semnătura bootloader         │
│             nu mai e validă → firmware-ul nu mai boot-ează      │
└─────────────────────────────────────────────────────────────────┘
```

### 15.8 Întrebări frecvente despre chei

**Î: Ce se întâmplă dacă cineva schimbă firmware-ul de pe flash?**
R: La boot, bootloader-ul recalculează SHA-256 și găsește hash diferit de cel din TLV.
Rezultat: firmware-ul nu pornește.

**Î: Ce se întâmplă dacă cineva pune un firmware semnat cu altă cheie?**
R: Bootloader-ul calculează SHA256(cheie_publică_din_OBK) și compară cu KEYHASH
din TLV-ul firmware-ului nou. Sunt diferite → firmware-ul refuzat.

**Î: Poate cineva să modifice și semnătura din TLV?**
R: Nu. Semnătura ECDSA poate fi generată doar cu cheia privată. Fără ea,
atacatorul nu poate produce o semnătură validă pentru firmware-ul modificat.

**Î: De ce sunt DOUĂ verificări separate (bootloader + aplicație)?**
R: Bootloader-ul verifică la FIECARE boot (protejează contra firmware corupt pe flash).
Aplicația verifică la OTA (protejează contra firmware malițios primit prin rețea, ÎNAINTE
de a-l scrie pe flash). Sunt două linii de apărare independente.

**Î: Ce se întâmplă dacă pierd cheia privată?**
R: Nu mai poți semna firmware nou. Plăcile existente funcționează dar nu pot fi actualizate.
Soluția: generezi chei noi + re-provisionezi OBKeys pe toate plăcile (regression + re-flash).

**Î: TLV-urile (KEYHASH, SHA256, ECDSA) pot fi falsificate?**  
R: KEYHASH și SHA256 sunt doar hash-uri — teoretic pot fi recalculate.
Dar semnătura ECDSA acoperă TOTUL (header + payload + protected TLV).
Fără cheia privată, atacatorul nu poate genera o semnătură validă care să
corespundă hash-ului firmware-ului modificat.

### 15.9 Rezumat vizual pe o singură pagină

```
    ╔═══════════════╗
    ║  CHEIE PRIVATĂ ║  ← Rămâne DOAR pe PC (sau în HSM)
    ║  (secretă)     ║
    ╚═══════╤═══════╝
            │
    ┌───────▼────────┐        ┌──────────────────┐
    │  SEMNEAZĂ FW   │        │  GENEREAZĂ OBK   │
    │  (do_sign.py)  │        │  (TPC)           │
    │                │        │                  │
    │  FW + SHA256 + │        │  hash(pub_key)   │
    │  ECDSA_Sign()  │        │  → Config.obk    │
    └───────┬────────┘        └────────┬─────────┘
            │                          │
    ┌───────▼──────────┐       ┌───────▼─────────────┐
    │  Flash Extern     │       │  OBKeys (intern)     │
    │  0x90000000       │       │  0x0FFD0900          │
    │                   │       │                      │
    │  [Header]         │       │  [Cheie Publică      │
    │  [Firmware]       │       │   91 bytes ECDSA]    │
    │  [KEYHASH]◄───────┼───────┤                      │
    │  [SHA256]         │  match│  bootutil_keys[0]    │
    │  [ECDSA sig]◄─────┼───┐  │  .key = &PubKey      │
    └──────────────────┘   │  └──────────────────────┘
                           │         │
                    verify │         │ read pubkey
                           │         │
                    ┌──────▼─────────▼───────────┐
                    │    ECDSA_Verify(            │
                    │      pubkey_din_OBK,        │
                    │      SHA256_din_flash,       │
                    │      semnătura_din_TLV       │
                    │    )                         │
                    │                              │
                    │    v == r ?                   │
                    │    ✓ DA  → Boot OK            │
                    │    ✗ NU  → REFUZAT            │
                    └──────────────────────────────┘
```

---

*Documentație generată pentru proiectul de disertație — Secure Supply Chain Boot cu actualizare OTA pe STM32H7S3L8*
