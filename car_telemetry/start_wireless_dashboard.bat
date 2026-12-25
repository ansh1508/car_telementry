@echo off
rem Double-click to open the live dashboard with no cable. The phone app works at the same time.
rem First: phone hotspot on, laptop joined to it, car battery on.
cd /d "%~dp0"
python -c "import serial" 2>nul || (
  echo Installing pyserial, one time only...
  python -m pip install --user pyserial
)
python usb_bridge.py --wifi %*
pause
