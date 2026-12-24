; Hephaestus installer for Windows (Inno Setup 6).
;   iscc /DAppVersion=0.1.0-alpha.1 /DSourceDir=<folder with Hephaestus.exe> /DOutputDir=<out> hephaestus.iss
; Installs for the current user (no administrator prompt) into
; %LOCALAPPDATA%\Programs\Hephaestus. User data (%APPDATA%\Hephaestus) is never
; touched by setup or uninstall.

#ifndef AppVersion
  #define AppVersion "0.0.0-dev"
#endif
#ifndef SourceDir
  #error Pass /DSourceDir=<folder with Hephaestus.exe>
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif

[Setup]
AppId={{6F2B7C1E-4D5A-4E8B-9C3F-2A1D0E7B5C94}
AppName=Hephaestus
AppVersion={#AppVersion}
AppPublisher=Gabriele Cafaro
AppPublisherURL=https://github.com/scafuz/hephaestus
AppSupportURL=https://github.com/scafuz/hephaestus/issues
DefaultDirName={autopf}\Hephaestus
DefaultGroupName=Hephaestus
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir={#OutputDir}
OutputBaseFilename=Hephaestus-{#AppVersion}-windows-x64-setup
SetupIconFile={#SourcePath}\..\..\apps\desktop\windows\Hephaestus.ico
UninstallDisplayIcon={app}\Hephaestus.exe
LicenseFile={#SourceDir}\LICENSE.md
Compression=lzma2
SolidCompression=yes
WizardStyle=modern

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "italian"; MessagesFile: "compiler:Languages\Italian.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Hephaestus"; Filename: "{app}\Hephaestus.exe"
Name: "{autodesktop}\Hephaestus"; Filename: "{app}\Hephaestus.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Hephaestus.exe"; Description: "{cm:LaunchProgram,Hephaestus}"; Flags: nowait postinstall skipifsilent
