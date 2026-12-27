@echo off
setlocal
set "UE=%UE_59_ROOT%"
if not defined UE set "UE=C:\Program Files\Epic Games\UE_5.9"
set "PROJECT=%~dp0src_game\ALIVEGame.uproject"
set "EDITOR=%UE%\Engine\Binaries\Win64\UnrealEditor.exe"
if not exist "%EDITOR%" (
  echo UE 5.9 not found. Set UE_59_ROOT to your UE_5.9 folder.
  goto fail
)
if not exist "%PROJECT%" (
  echo Missing ALIVEGame.uproject. Keep this script at the repository root.
  goto fail
)
if /I "%~1"=="build" goto build
if exist "%~dp0src_game\Binaries\Win64\UnrealEditor-ALIVEGame.dll" goto play
:build
call "%UE%\Engine\Build\BatchFiles\Build.bat" ALIVEGameEditor Win64 Development "%PROJECT%" -WaitMutex -NoHotReloadFromIDE
if errorlevel 1 goto fail
:play
start "ALIVE Motion Arcade" "%EDITOR%" "%PROJECT%" -game -windowed -ResX=1280 -ResY=720 -nosplash -NoP4 -Log=ArcadePlay.log
exit /b 0
:fail
echo Close ALIVE and Unreal Editor before rebuilding. See docs\PLAY.md for setup.
pause
exit /b 1
