; Inno Setup script for Win2Stat.
; Build the Release exe first (build-dist\Release), then compile with ISCC.exe.

#define AppName "Win2Stat"
#define AppVersion "0.1.0"
#define BuildDir "..\build-dist\Release"

[Setup]
AppId={{6F3B2C1A-8E4D-4F7A-9B2E-5C1D7A3E9F40}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Aaron Snyder
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=Win2Stat-Setup
UninstallDisplayIcon={app}\Win2Stat.exe
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Additional shortcuts:"

[Files]
Source: "{#BuildDir}\Win2Stat.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#BuildDir}\assets\*"; DestDir: "{app}\assets"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\{#AppName}"; Filename: "{app}\Win2Stat.exe"; WorkingDir: "{app}"
Name: "{group}\Uninstall {#AppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\Win2Stat.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\Win2Stat.exe"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent
