; Installer for Windows (Inno Setup 6) of either desktop app: Hephaestus (the rig
; editor, /DEdition=rig, the default) or Hephaestus LIVE (the mixing console,
; /DEdition=live). Two separate programs, each with its own AppId, folder and shortcuts.
;   iscc /DAppVersion=0.1.0-alpha.1 /DEdition=rig /DSourceDir=<folder with the .exe> /DOutputDir=<out> hephaestus.iss
; Installs for the current user (no administrator prompt) into
; %LOCALAPPDATA%\Programs\<name>. User data (%APPDATA%\Hephaestus) is never
; touched by setup or uninstall.

#ifndef AppVersion
  #define AppVersion "0.0.0-dev"
#endif
#ifndef SourceDir
  #error Pass /DSourceDir=<folder with the app's .exe>
#endif
#ifndef OutputDir
  #define OutputDir "."
#endif
#ifndef Edition
  #define Edition "rig"
#endif
#if Edition == "live"
  #define AppName "Hephaestus LIVE"
  #define AppGuid "{{4010D8C8-4C00-4717-8FBE-FE1F6884505B}"
  #define AppIcon "HephaestusLive.ico"
  #define FileBase "Hephaestus-LIVE"
#else
  #define AppName "Hephaestus"
  #define AppGuid "{{6F2B7C1E-4D5A-4E8B-9C3F-2A1D0E7B5C94}"
  #define AppIcon "Hephaestus.ico"
  #define FileBase "Hephaestus"
#endif
#define AppExe AppName + ".exe"

[Setup]
AppId={#AppGuid}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=Gabriele Cafaro
AppPublisherURL=https://github.com/scafuz/hephaestus
AppSupportURL=https://github.com/scafuz/hephaestus/issues
DefaultDirName={autopf}\{#AppName}
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir={#OutputDir}
OutputBaseFilename={#FileBase}-{#AppVersion}-windows-x64-setup
SetupIconFile={#SourcePath}\..\..\apps\desktop\windows\{#AppIcon}
UninstallDisplayIcon={app}\{#AppExe}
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
Name: "{group}\{#AppName}"; Filename: "{app}\{#AppExe}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExe}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#AppExe}"; Description: "{cm:LaunchProgram,{#AppName}}"; Flags: nowait postinstall skipifsilent
