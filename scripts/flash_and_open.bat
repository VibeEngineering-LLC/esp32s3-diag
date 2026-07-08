@echo off
echo === esp32s3-diag: flash + open ===
echo.
echo Available COM ports:
powershell -NoProfile -Command "Get-CimInstance Win32_PnPEntity | Where-Object { $_.Name -match 'COM\d' } | Select-Object -ExpandProperty Name"
echo.
set /p COM=Enter COM port (e.g. COM14):
if "%COM%"=="" ( echo ERROR: no port entered. & pause & exit /b 1 )
echo Using: %COM%
echo.
set ROOTDIR=%~dp0..
set BIN=%ROOTDIR%\build\esp32s3_diag.bin
set BOOT=%ROOTDIR%\build\bootloader\bootloader.bin
set PART=%ROOTDIR%\build\partition_table\partition-table.bin
if not exist "%BIN%" ( echo ERROR: build not found: %BIN% & pause & exit /b 1 )
echo Flashing...
python -m esptool --chip esp32s3 -p %COM% -b 460800 --before default_reset --after hard_reset write_flash --flash_mode dio --flash_size 16MB --flash_freq 80m 0x0 "%BOOT%" 0x8000 "%PART%" 0x10000 "%BIN%"
if errorlevel 1 ( echo. & echo FLASH ERROR. & pause & exit /b 1 )
echo.
echo Waiting for boot (10s)...
timeout /t 10 /nobreak >nul
start "" http://esp32s3-diag.local/
echo Opened: http://esp32s3-diag.local/
echo.
pause
