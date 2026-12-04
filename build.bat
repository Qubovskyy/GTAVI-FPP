@echo off
rem Builds both versions into build\: fp_camera.dll (a VILoader mod) and standalone\xinput1_4.dll (no loader).
rem Run from a "x64 Native Tools Command Prompt for VS" (or after vcvars64.bat).
setlocal
cd /d "%~dp0"
if not exist build\standalone mkdir build\standalone
cl /nologo /std:c++17 /O2 /W4 /LD /EHsc /Iinclude /Fobuild\ /Fe:build\fp_camera.dll src\fp_camera.cpp || exit /b 1
cl /nologo /std:c++17 /O2 /W4 /LD /EHsc /Iinclude /Fobuild\standalone\ /Fe:build\standalone\xinput1_4.dll ^
   src\fp_camera.cpp standalone\standalone.cpp user32.lib psapi.lib || exit /b 1
copy /y fp_camera.ini build\ >nul
copy /y fp_camera.ini build\standalone\ >nul
