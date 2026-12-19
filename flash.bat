@echo off
setlocal
cd /d "%~dp0"
echo ESP32 Space Shooter - build and upload
py -m platformio --version >nul 2>&1
if errorlevel 1 goto missing
echo Connect the ESP32 by USB. Close other serial monitors.
echo Enter a port such as COM3, or leave blank for automatic detection.
set /p "ESP32_PORT=Port: "
if defined ESP32_PORT goto chosen
py -m platformio run -e nodemcu-32s -t upload
goto result
:chosen
py -m platformio run -e nodemcu-32s -t upload --upload-port "%ESP32_PORT%"
:result
if errorlevel 1 goto failed
echo Upload complete. Press EN on the board if it does not start.
pause
exit /b 0
:missing
echo PlatformIO is missing. Install Python, then run: py -m pip install -U platformio
pause
exit /b 1
:failed
echo Upload failed. Check the port, USB cable and driver. See README.md.
pause
exit /b 1
