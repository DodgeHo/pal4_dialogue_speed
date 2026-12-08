@echo off
REM Build dialogue_speed.dll (x86).
REM Works from a plain command prompt: locates Visual Studio via vswhere,
REM or reuses an existing Developer Command Prompt environment.
setlocal

set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not defined VCINSTALLDIR if exist "%VSWHERE%" (
    for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
)
if not defined VCINSTALLDIR if defined VSDIR call "%VSDIR%\VC\Auxiliary\Build\vcvars32.bat" >nul 2>&1

if not defined VCINSTALLDIR (
    echo Run this from a Visual Studio x86 Developer Command Prompt, or install the C++ build tools.
    exit /b 1
)

cd /d "%~dp0"
if not exist "build\bin" mkdir "build\bin"
cl /nologo /LD /EHsc /O2 /utf-8 /std:c++17 /I"include" src\dialogue_speed.cpp /Fo:"build\\" /Fe:"build\bin\dialogue_speed.dll" /link /DEF:"src\dialogue_speed.def"
