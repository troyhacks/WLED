@echo off
setlocal EnableDelayedExpansion
REM ============================================================================
REM  {{SCRIPT_NAME}} - put the WLED-MM firmware on an {{CHIP_LABEL}}
REM
REM  Usage:   {{SCRIPT_NAME}} [COMx]
REM
REM  Everything this script needs is in this folder: esptool.exe and the
REM  firmware images.  There is nothing to install.
REM
REM  Before the first run, the board has to be in DOWNLOAD MODE:
REM     hold BOOT, press RESET, release BOOT
REM
REM<<REV3>>
REM  This firmware is for the rev 3 chip ONLY (the chip reports "revision
REM  v3.2").  It will not run on the older P4, and the older firmware will
REM  not run on it.  The script reads the chip revision and stops if the
REM  board on the port is the other one.
REM<<END>>
REM<<OLD_P4>>
REM  This firmware is for the OLDER P4 chip ("ES pre rev.300") only.  It
REM  will not run on the rev 3 chip, and the rev 3 firmware will not run on
REM  it.  The script reads the chip revision and stops if the board on the
REM  port is the rev 3.
REM<<END>>
REM ============================================================================

cd /d "%~dp0"

set "PORT=%~1"
set "FACTORY=firmware.factory.bin"
set "CMD="

if not exist "%FACTORY%" (
    echo.
    echo %FACTORY% is missing from this folder.
    pause
    exit /b 1
)

REM ---- the flasher ----------------------------------------------------------
REM  The bundled esptool.exe is the Espressif build for Windows; it needs
REM  nothing else.  If it is gone, fall back to an esptool on this machine.
if exist "%~dp0esptool.exe" (
    set "CMD=""%~dp0esptool.exe"""
) else (
    where esptool >nul 2>&1
    if not errorlevel 1 set "CMD=esptool"
    if not defined CMD (
        where python >nul 2>&1
        if not errorlevel 1 set "CMD=python -m esptool"
    )
)
if not defined CMD (
    echo.
    echo There is no esptool: esptool.exe is missing from this folder, and
    echo this machine has no esptool either.
    echo Put esptool.exe back next to this script and run it again.
    pause
    exit /b 1
)

REM ---- which port? ----------------------------------------------------------
if not "%PORT%"=="" goto haveport

set "PORTFILE=%TEMP%\wled_ports.txt"
powershell -NoProfile -Command "Get-CimInstance Win32_SerialPort | Where-Object { $_.PNPDeviceID -match 'VID_303A' } | ForEach-Object { $_.DeviceID }" > "%PORTFILE%" 2>nul
set "N=0"
set "PORTLIST="
for /f "usebackq delims=" %%P in ("%PORTFILE%") do (
    set /a N+=1
    set "PORTLIST=!PORTLIST!%%P "
    if !N! == 1 set "PORT=%%P"
)
if !N! == 0 (
    echo.
    echo No Espressif board found on this machine.
    echo.
    echo   - the USB cable has to be a data cable, and it has to be in the
    echo     USB port that the USB-Serial/JTAG is on
    echo   - check "Device Manager" for a "USB Serial Device (COMx)"
    echo   - if the board is not listed at all, install the USB driver
    echo.
    pause
    exit /b 1
)
if !N! GTR 1 (
    echo.
    echo There are !N! Espressif boards on this machine.  Run this script again
    echo with the port of the board you mean:
    echo.
    for %%P in (!PORTLIST!) do echo     {{SCRIPT_NAME}} %%P
    echo.
    echo Pointing it at the wrong board is safe: the script reads the chip
    echo and stops if it is not the one this firmware is for.
    echo.
    pause
    exit /b 1
)
echo Using port %PORT%
goto haveport

:haveport
REM ---- what is on that port? -------------------------------------------------
set "IDOUT=%TEMP%\wled_chip.txt"
%CMD% --chip {{CHIP}} --port %PORT% chip-id > "%IDOUT%" 2>&1
if errorlevel 1 %CMD% --chip {{CHIP}} --port %PORT% chip_id > "%IDOUT%" 2>&1

REM<<REV3>>
REM  The rev 3 image does not boot on the older chip, so check first.
findstr /C:"revision v1" /C:"revision v2" "%IDOUT%" >nul
if not errorlevel 1 (
    echo.
    echo The board on %PORT% is NOT a rev 3 chip:
    findstr /C:"Chip type" "%IDOUT%"
    echo.
    echo The rev 3 firmware will not boot on it, so this script stops here.
    echo Find the port of the rev 3 board and run this again with that port.
    pause
    exit /b 1
)
REM<<END>>
REM<<OLD_P4>>
REM  The older image does not boot on the rev 3 chip, so check first.
findstr /C:"revision v3" "%IDOUT%" >nul
if not errorlevel 1 (
    echo.
    echo The board on %PORT% is a rev 3 chip:
    findstr /C:"Chip type" "%IDOUT%"
    echo.
    echo This firmware is for the OLDER P4 chip, and it will not boot on the
    echo rev 3.  Use the rev 3 bundle for that board.
    pause
    exit /b 1
)
REM<<END>>

findstr /C:"Chip type" "%IDOUT%" >nul
if errorlevel 1 (
    echo.
    echo The board on %PORT% did not answer.
    echo.
    echo   - put it in download mode: hold BOOT, press RESET, release BOOT
    echo   - check the cable: it has to be a data cable
    echo   - check "Device Manager" for a "USB Serial Device (COMx)"
    echo.
    echo If the board is already running WLED, it can also be flashed from
    echo the web interface: "Settings" - "Update" - choose firmware.factory.bin
    echo.
    pause
    exit /b 1
)
findstr /C:"Chip type" "%IDOUT%"

REM ---- the flash ------------------------------------------------------------
echo.
echo Flashing the WLED-MM firmware to %PORT% ...
echo.

%CMD% {{NO_STUB_FLAG}}--chip {{CHIP}} --port %PORT% write-flash 0x0 "%FACTORY%"

REM<<STUB_RETRY>>
if errorlevel 1 (
    echo.
    echo The write did not go through.  Trying once more without esptool's
    echo stub flasher - it is slower, but it does not depend on the chip's
    echo RAM map ...
    echo.
    %CMD% --no-stub --chip {{CHIP}} --port %PORT% write-flash 0x0 "%FACTORY%"
)
REM<<END>>

if errorlevel 1 (
    echo.
    echo The flash did not go through.  Three things to try:
    echo   - the port: run "Device Manager" and look for "USB Serial Device"
    echo   - download mode: hold BOOT, press RESET, release BOOT, and try again
    echo   - the cable: a charge-only cable cannot carry data
    echo.
    pause
    exit /b 1
)

echo.
echo Done.  The board restarts and is on the network in about 20 seconds.
echo.
echo   - watch the USB console to see the address it takes
echo   - the web interface is at http://that-address/
echo   - the first start formats the settings partition, so the board comes
echo     up with the factory settings
echo.
pause
