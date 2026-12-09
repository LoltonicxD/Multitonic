; Installeur Windows de l'application TempTaff autonome (Inno Setup 6)
; Compilé par la CI : iscc /DAppVersion=x.y.z packaging\windows\temptaff.iss
; Attend l'application déployée dans dist\TempTaff (exe + DLL Qt).

#ifndef AppVersion
  #define AppVersion "0.16.0"
#endif

[Setup]
AppId={{CB525345-B560-4CA8-8C28-185B591C92B4}
AppName=TempTaff
AppVersion={#AppVersion}
AppVerName=TempTaff {#AppVersion}
AppPublisher=LoltonicxD
DefaultDirName={autopf}\TempTaff
DefaultGroupName=TempTaff
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\TempTaff.exe
OutputDir=..\..\dist
OutputBaseFilename=TempTaff-Setup
SetupIconFile=..\..\resources\windows\temptaff.ico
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
Source: "..\..\dist\TempTaff\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\TempTaff"; Filename: "{app}\TempTaff.exe"
Name: "{group}\{cm:UninstallProgram,TempTaff}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\TempTaff"; Filename: "{app}\TempTaff.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\TempTaff.exe"; Description: "{cm:LaunchProgram,TempTaff}"; Flags: nowait postinstall skipifsilent
; Après une mise à jour silencieuse lancée depuis le bouton « Mise à jour », on relance TempTaff.
Filename: "{app}\TempTaff.exe"; Flags: nowait skipifnotsilent
