@echo off
REM ============================================================================
REM  Blue Coast - build a playable Windows package (one double-click).
REM  Output: Blue-Coast-Boating-Sim\Packaged\Windows\BlueCoast.exe
REM  Copy the whole "Windows" folder to your friend (zip it, ~several GB).
REM ============================================================================
setlocal
set "PROJECT=%~dp0BlueCoast.uproject"
set "OUT=%~dp0Packaged"

REM Unreal Engine location (change this line if you installed it somewhere else)
set "UE=C:\Program Files\Epic Games\UE_5.9"
if not exist "%UE%\Engine\Build\BatchFiles\RunUAT.bat" set "UE=C:\Program Files\Epic Games\UE_5.4"
if not exist "%UE%\Engine\Build\BatchFiles\RunUAT.bat" set "UE=C:\Program Files\Epic Games\UE_5.5"
if not exist "%UE%\Engine\Build\BatchFiles\RunUAT.bat" (
  echo Could not find Unreal Engine. Edit Package.bat and set the UE= line to your install folder.
  pause
  exit /b 1
)

echo Packaging Blue Coast with "%UE%" ...
echo This takes 20-90 minutes the first time (shader compiling). Leave it running.
call "%UE%\Engine\Build\BatchFiles\RunUAT.bat" BuildCookRun ^
  -project="%PROJECT%" -noP4 -platform=Win64 -clientconfig=Development ^
  -build -cook -stage -pak -iostore -prereqs -archive -archivedirectory="%OUT%" -utf8output

if errorlevel 1 (
  echo.
  echo PACKAGING FAILED. Scroll up to the first line containing "Error" and send it to Claude.
  pause
  exit /b 1
)
echo.
echo DONE. Your game is in: %OUT%\Windows\BlueCoast.exe
echo Zip the whole "%OUT%\Windows" folder and send it to your friend.
explorer "%OUT%\Windows"
pause
