@echo off
setlocal
title HH 4.0 Robotic Hand Server

set "BACKEND=E:\HH 4.0\dashboard\backend\main.py"
set "SERIAL_PORT=COM8"
set "BAUD=115200"
set "TCP_HOST=172.26.61.43"
set "TCP_PORT=8765"

if not exist "%BACKEND%" (
    echo [ERROR] Could not find "%BACKEND%"
    pause
    exit /b 1
)

set "ARG=%~1"
if /I "%ARG%"=="serial" goto :mode_serial
if /I "%ARG%"=="wifi"   goto :mode_wifi
if /I "%ARG%"=="tcp"    goto :mode_wifi
if /I "%ARG%"=="sim"    goto :mode_sim
if /I "%ARG%"=="simulate" goto :mode_sim

echo ============================================
echo   HH 4.0 Robotic Hand - Start Dev Server
echo ============================================
echo   1. USB Serial  (%SERIAL_PORT% @ %BAUD%)  [with Camera]
echo   2. Wi-Fi TCP   (%TCP_HOST%:%TCP_PORT%)   [with Camera]
echo   3. Simulate    (Local, no hardware)      [with Camera]
echo ============================================
set /p "CHOICE=Select mode [1/2/3, Enter=1]: "
if "%CHOICE%"=="" set "CHOICE=1"
if "%CHOICE%"=="1" goto :mode_serial
if "%CHOICE%"=="2" goto :mode_wifi
if "%CHOICE%"=="3" goto :mode_sim
echo Invalid choice.
pause
exit /b 1

:mode_serial
set "CMD_ARGS=--mode serial --serial %SERIAL_PORT% --baud %BAUD%"
goto :launch

:mode_wifi
set "CMD_ARGS=--mode tcp --tcp-host %TCP_HOST% --tcp-port %TCP_PORT%"
goto :launch

:mode_sim
set "CMD_ARGS=--mode simulate"
goto :launch

:launch
echo.
echo Stopping any old backend/vision process on port 8000...
powershell -NoProfile -Command "Get-CimInstance Win32_Process -Filter 'Name=''python.exe''' | Where-Object { $_.CommandLine -match 'dashboard\\backend\\main\.py|vision\\main\.py' } | ForEach-Object { Stop-Process -Id $_.ProcessId -Force -ErrorAction SilentlyContinue }" >nul 2>&1
timeout /t 1 /nobreak >nul

echo Opening http://127.0.0.1:8000 in 3 seconds...
start "" cmd /c "timeout /t 3 /nobreak >nul && start http://127.0.0.1:8000"

echo Starting: python "%BACKEND%" %CMD_ARGS%
echo (Press Ctrl+C to stop server and camera)
echo.
python "%BACKEND%" %CMD_ARGS%
pause
