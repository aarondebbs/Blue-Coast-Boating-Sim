@echo off
rem Blue Coast - one-click Windows package (Shipping) and optional installer.
rem Run from anywhere. Set UE_ROOT first if Unreal is not in the default place, e.g.
rem   set UE_ROOT=D:\Epic\UE_5.9
setlocal
set "ROOT=%~dp0..\.."
set "PROJECT=%ROOT%\BlueCoast.uproject"
if "%UE_ROOT%"=="" set "UE_ROOT=C:\Program Files\Epic Games\UE_5.9"
set "UAT=%UE_ROOT%\Engine\Build\BatchFiles\RunUAT.bat"
set "OUT=%ROOT%\Packaged"

if not exist "%UAT%" (
  echo Could not find Unreal at "%UE_ROOT%".
  echo Set UE_ROOT to your Unreal Engine 5.9 folder and run this again.
  exit /b 1
)

echo === Building, cooking and packaging Blue Coast (Shipping, Win64) ===
call "%UAT%" BuildCookRun -project="%PROJECT%" -noP4 -platform=Win64 -clientconfig=Shipping -serverconfig=Shipping ^
  -build -cook -allmaps -stage -pak -iostore -compressed -prereqs -archive -archivedirectory="%OUT%" -utf8output
if errorlevel 1 (
  echo.
  echo Packaging FAILED - scroll up for the first error, or paste the log to Claude.
  exit /b 1
)
echo.
echo Game packaged to: %OUT%\Windows   ^(zip that folder to share it^)

rem Installer (needs the free Inno Setup 6: https://jrsoftware.org/isinfo.php)
set "ISCC=%ProgramFiles(x86)%\Inno Setup 6\ISCC.exe"
if not exist "%ISCC%" set "ISCC=%ProgramFiles%\Inno Setup 6\ISCC.exe"
if not exist "%ISCC%" (
  echo Inno Setup 6 not found - skipping the installer. Install it to also get BlueCoastSetup.exe.
  exit /b 0
)
echo === Building installer ===
"%ISCC%" /DSourceDir="%OUT%\Windows" /DOutputDir="%OUT%" "%~dp0BlueCoast.iss"
if errorlevel 1 (
  echo Installer FAILED.
  exit /b 1
)
echo Installer written to: %OUT%\BlueCoastSetup.exe
exit /b 0
