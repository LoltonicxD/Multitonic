; Installeur Windows de Multitonic (Inno Setup 6)
; Compilé par la CI : iscc /DAppVersion=x.y.z packaging\windows\multitonic.iss
; Attend l'application déployée dans dist\Multitonic (exe + DLL Qt + ffmpeg).

#ifndef AppVersion
  #define AppVersion "0.11.0"
#endif

[Setup]
AppId={{8F6C2B7E-4C1A-4E8B-9C5D-3A7E1F0B2D64}
AppName=Multitonic
AppVersion={#AppVersion}
AppVerName=Multitonic {#AppVersion}
AppPublisher=LoltonicxD
DefaultDirName={autopf}\Multitonic
DefaultGroupName=Multitonic
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\Multitonic.exe
OutputDir=..\..\dist
OutputBaseFilename=Multitonic-Setup
SetupIconFile=..\..\resources\windows\multitonic.ico
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequiredOverridesAllowed=dialog
CloseApplications=yes
UsePreviousAppDir=yes

[Languages]
Name: "french"; MessagesFile: "compiler:Languages\French.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "..\..\dist\Multitonic\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Multitonic"; Filename: "{app}\Multitonic.exe"
Name: "{group}\{cm:UninstallProgram,Multitonic}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Multitonic"; Filename: "{app}\Multitonic.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\Multitonic.exe"; Description: "{cm:LaunchProgram,Multitonic}"; Flags: nowait postinstall skipifsilent
; Après une mise à jour silencieuse lancée depuis l'application, on la relance.
Filename: "{app}\Multitonic.exe"; Flags: nowait skipifnotsilent
