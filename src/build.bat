@echo off
chcp 936 >nul
setlocal enabledelayedexpansion
cd /d "%~dp0"

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
    echo [ERROR] vswhere.exe not found. Please install Visual Studio Build Tools.
    exit /b 1
)

for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do (
    set "VSDIR=%%I"
)
if not defined VSDIR (
    for /f "usebackq delims=" %%I in (`"%VSWHERE%" -latest -property installationPath`) do (
        set "VSDIR=%%I"
    )
)

set "VCVARS32=%VSDIR%\VC\Auxiliary\Build\vcvars32.bat"
if not exist "%VCVARS32%" (
    echo [ERROR] vcvars32.bat not found under "%VSDIR%".
    exit /b 1
)

set "OUT_L4D2=..\presets\left4dead2\addons\srcds_timer_unlock"
set "OUT_ASRD=..\presets\reactivedrop\addons\srcds_timer_unlock"
set "OUT_BIN=..\³ÌÐò"
if not exist "%OUT_L4D2%" mkdir "%OUT_L4D2%"
if not exist "%OUT_ASRD%" mkdir "%OUT_ASRD%"
if not exist "%OUT_BIN%" mkdir "%OUT_BIN%"

echo [1/2] Building srcds_timer_unlock.dll (x86)...
cmd /c "call "%VCVARS32%" >nul && cl /nologo /O2 /MT /W4 /EHsc /D_CRT_SECURE_NO_WARNINGS /LD srcds_timer_unlock.cpp /Fe:"%OUT_L4D2%\srcds_timer_unlock.dll" /link /OPT:REF /OPT:ICF /DLL kernel32.lib"
if errorlevel 1 exit /b 1
copy /y "%OUT_L4D2%\srcds_timer_unlock.dll" "%OUT_ASRD%\srcds_timer_unlock.dll" >nul
if errorlevel 1 exit /b 1

echo [2/2] Building SleepTest.exe (x86)...
cmd /c "call "%VCVARS32%" >nul && cl /nologo /O2 /MT /W4 /EHsc /D_CRT_SECURE_NO_WARNINGS SleepTest.cpp /Fe:"%OUT_BIN%\SleepTest.exe" /link /OPT:REF /OPT:ICF kernel32.lib advapi32.lib"
if errorlevel 1 exit /b 1

del /q *.obj *.exp *.lib "%OUT_L4D2%\*.exp" "%OUT_L4D2%\*.lib" "%OUT_ASRD%\*.exp" "%OUT_ASRD%\*.lib" >nul 2>nul
echo Build Succeeded!
exit /b 0
