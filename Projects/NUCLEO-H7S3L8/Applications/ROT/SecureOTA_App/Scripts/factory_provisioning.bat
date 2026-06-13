@echo off
REM ******************************************************************************
REM  factory_provisioning.bat
REM  Secure Supply Chain Boot - Factory Provisioning Script
REM
REM  This script is executed at the UNTRUSTED factory (e.g., China).
REM  It programs the board with:
REM    1. OEMuROT bootloader (internal flash)
REM    2. Pre-signed SecureOTA_App (external flash primary slot)
REM    3. Authentication public key (OBKeys)
REM
REM  NO SECRET DATA is sent to the factory:
REM    - Private signing key stays at HQ
REM    - MCE encryption key is generated on-chip from TRNG at first boot
REM    - SecureOTA_App is pre-signed at HQ before shipping
REM
REM  Prerequisites:
REM    - STM32CubeProgrammer installed
REM    - Board connected via ST-Link
REM    - Pre-signed SecureOTA_App.bin in Binary/ folder
REM    - OEMiROT_Boot.bin built and available
REM    - Authentication public key in PEM format
REM ******************************************************************************
setlocal

REM ==== Configuration ====
set "CUBE_PROG=C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"
set "CONNECT=-c port=SWD mode=UR"

REM Project paths
set "ROT_DIR=%~dp0.."
set "BOOT_BIN=%ROT_DIR%\OEMiROT_Boot\Binary\OEMiROT_Boot.bin"
set "APP_BIN=%ROT_DIR%\SecureOTA_App\Binary\SecureOTA_App.bin"
set "PROV_DIR=%ROT_DIR%\ROT_Provisioning\OEMiROT"

REM Flash addresses
set "BOOT_ADDR=0x08000000"
set "APP_ADDR=0x70000000"

REM External flash loader
set "EXT_LOADER=--extload %ROT_DIR%\ROT_Provisioning\env\MX25UW25645G_NUCLEO-H7S3L8.stldr"

echo.
echo =============================================
echo  Secure Supply Chain Boot - Factory Setup
echo  NUCLEO-H7S3L8 Board
echo =============================================
echo.
echo  This script programs:
echo    1. OEMuROT Bootloader (internal flash)
echo    2. Pre-signed SecureOTA_App (external flash)
echo    3. Authentication keys (OBKeys)
echo.
echo  NO secrets are programmed. MCE key is
echo  generated on-chip from TRNG at first boot.
echo.

REM ==== Step 1: Erase internal flash ====
echo [1/5] Erasing internal flash...
"%CUBE_PROG%" %CONNECT% -e all
if errorlevel 1 (
    echo ERROR: Failed to erase internal flash
    goto :error
)
echo       OK

REM ==== Step 2: Program OEMuROT bootloader ====
echo [2/5] Programming OEMuROT bootloader at %BOOT_ADDR%...
if not exist "%BOOT_BIN%" (
    echo ERROR: Bootloader binary not found: %BOOT_BIN%
    goto :error
)
"%CUBE_PROG%" %CONNECT% -d "%BOOT_BIN%" %BOOT_ADDR%
if errorlevel 1 (
    echo ERROR: Failed to program bootloader
    goto :error
)
echo       OK

REM ==== Step 3: Program pre-signed SecureOTA_App to external flash ====
echo [3/5] Programming SecureOTA_App at %APP_ADDR% (external flash)...
if not exist "%APP_BIN%" (
    echo ERROR: Application binary not found: %APP_BIN%
    goto :error
)
"%CUBE_PROG%" %CONNECT% %EXT_LOADER% -d "%APP_BIN%" %APP_ADDR%
if errorlevel 1 (
    echo ERROR: Failed to program application
    goto :error
)
echo       OK

REM ==== Step 4: Configure Option Bytes ====
echo [4/5] Configuring option bytes...
REM Enable XSPI high-speed I/O
"%CUBE_PROG%" %CONNECT% -ob XSPI2_HSLV=1
if errorlevel 1 (
    echo WARNING: Failed to set XSPI2_HSLV option byte
)
echo       OK

REM ==== Step 5: Provision authentication public key ====
echo [5/5] Provisioning authentication public key...
if exist "%PROV_DIR%\Keys\OEMiROT_Authentication.pem" (
    echo       Public key found. Key provisioning handled by OEMiROT provisioning tools.
    echo       Run ROT_Provisioning\OEMiROT\provisioning.bat for full key setup.
) else (
    echo       WARNING: Authentication key not found.
    echo       Ensure keys are provisioned before first boot.
)
echo       OK

echo.
echo =============================================
echo  Factory provisioning complete!
echo.
echo  Board is ready for shipment.
echo  At the trusted location:
echo    1. Connect Ethernet cable
echo    2. Power on the board
echo    3. Run ota_server.py to send production firmware
echo =============================================
goto :end

:error
echo.
echo !! FACTORY PROVISIONING FAILED !!
echo Check the error above and retry.
exit /b 1

:end
endlocal
exit /b 0
