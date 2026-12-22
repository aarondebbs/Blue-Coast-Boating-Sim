; Blue Coast installer (Inno Setup 6). Built by package_windows.bat, which passes SourceDir and OutputDir.
#ifndef SourceDir
  #define SourceDir "..\..\Packaged\Windows"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\Packaged"
#endif

[Setup]
AppId={{7B3C2E51-4A8F-4C2B-9E61-0B1C5A7D2F10}
AppName=Blue Coast
AppVersion=0.1
AppPublisher=Blue Coast
DefaultDirName={autopf}\Blue Coast
DefaultGroupName=Blue Coast
OutputDir={#OutputDir}
OutputBaseFilename=BlueCoastSetup
SetupIconFile=..\..\Build\Windows\Application.ico
UninstallDisplayIcon={app}\BlueCoast.exe
Compression=lzma2/ultra64
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
DisableProgramGroupPage=yes

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; GroupDescription: "Shortcuts:"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{group}\Blue Coast"; Filename: "{app}\BlueCoast.exe"
Name: "{autodesktop}\Blue Coast"; Filename: "{app}\BlueCoast.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Engine\Extras\Redist\en-us\UEPrereqSetup_x64.exe"; Parameters: "/quiet /norestart"; StatusMsg: "Installing Visual C++ runtime..."; Flags: skipifdoesntexist waituntilterminated
Filename: "{app}\BlueCoast.exe"; Description: "Play Blue Coast"; Flags: nowait postinstall skipifsilent
