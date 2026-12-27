@echo off
setlocal
if not defined VCToolsInstallDir (
  for /f "tokens=*" %%a in ('"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "VSROOT=%%a"
)
if not defined VCToolsInstallDir call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
cd build
set AGE=..\..\src_game\Source\ALIVEGame
cl /nologo /O2 /std:c++17 /EHsc /I%AGE%\Public ..\native\arcade_test.cpp %AGE%\Private\Core\AliveBiometricCalibration.cpp %AGE%\Private\Core\AliveEngagementFsm.cpp /Fe:arcade_test.exe || exit /b 1
arcade_test.exe
