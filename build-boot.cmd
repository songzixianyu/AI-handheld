@echo off
chcp 65001 >nul
setlocal
pushd "%~dp0d126-hubLua" || exit /b 1
python -B target\d12p\d126-demo124-nor\tools\webusb_boot.py >boot-build.log 2>&1
if errorlevel 1 (
 type boot-build.log
 popd
 exit /b 1
)
popd
