@echo off
setlocal
set SDK=D:\dpseek\wmr-handtrack\sdk\openvr-master
set OUT=%~dp0output
if not exist "%OUT%" mkdir "%OUT%"
cl /nologo /LD /EHsc /std:c++17 /O2 /MD /utf-8 /D_CRT_SECURE_NO_WARNINGS ^
  /I"%SDK%\headers" /I"%~dp0utils\driverlog" /I"%~dp0utils\vrmath" ^
  "%~dp0src\*.cpp" "%~dp0utils\driverlog\driverlog.cpp" ^
  /link /LIBPATH:"%SDK%\lib\win64" openvr_api.lib mfreadwrite.lib mfplat.lib mfuuid.lib ole32.lib user32.lib ^
  /OUT:"%OUT%\driver_wmr_headtrackers.dll"
if errorlevel 1 (echo BUILD FAILED & exit /b 1)
echo BUILD OK