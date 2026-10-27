@echo off
rem Double-click to open the live dashboard over the USB cable.
cd /d "%~dp0"
python -c "import serial" 2>nul || (
  echo Installing pyserial, one time only...
  python -m pip install --user pyserial
)
python usb_bridge.py %*
pause
