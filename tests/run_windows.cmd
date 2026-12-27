@echo off
setlocal
if not defined VCToolsInstallDir (
  for /f "tokens=*" %%a in ('"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "VSROOT=%%a"
)
if not defined VCToolsInstallDir call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" || exit /b 1
cd /d "%~dp0"
if not exist build mkdir build
cd build
set FW=..\..\firmware\Core
set AGE=..\..\src_game\Source\ALIVEGame
set FLAGS=/nologo /O2 /MD /I..\mocks\stm32_hal /I%FW%\Inc /I..\mocks\ue5_shim /I%AGE%\Public /DWCL_DEBUG_DUMP=0 /D_USE_MATH_DEFINES
cl %FLAGS% /std:c11 /c %FW%\Src\cobs.c %FW%\Src\alive.pb.c %FW%\Src\pb_common.c %FW%\Src\pb_encode.c %FW%\Src\pb_decode.c %FW%\Src\wcl.c %FW%\Src\bau_imu.c %FW%\Src\bau_ppg.c %FW%\Src\bau_gsr.c %FW%\Src\bau_haptics.c %FW%\Src\bau_scheduler.c ..\mocks\stm32_hal\hal_mock.c || exit /b 1
cl %FLAGS% /EHsc /std:c++17 /LD %AGE%\Private\AliveProto.cpp %AGE%\Private\Core\AliveBiometricCalibration.cpp %AGE%\Private\Core\AliveEngagementFsm.cpp %AGE%\Private\Core\AliveHapticDispatcher.cpp ..\native\alive_ffi.cpp cobs.obj alive.pb.obj pb_common.obj pb_encode.obj pb_decode.obj wcl.obj bau_imu.obj bau_ppg.obj bau_gsr.obj bau_haptics.obj bau_scheduler.obj hal_mock.obj /Fe:libalive_native.dll || exit /b 1
cd ..
python -m unittest discover -s unit || exit /b 1
python -m unittest discover -s e2e || exit /b 1
python -m unittest discover -s sim || exit /b 1
