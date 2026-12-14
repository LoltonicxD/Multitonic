; Installeur Windows de l'application « Régie Chauny » autonome (Inno Setup 6)
; Compilé par la CI : iscc /DAppVersion=x.y.z packaging\windows\regie.iss
; Attend l'application déployée dans dist\RegieChauny (exe + DLL Qt).

#ifndef AppVersion
  #define AppVersion "0.17.0"
#endif

[Setup]
AppId={{7E3A1C52-94D8-4B6F-A0E2-5C81D6F3B9A4}
AppName=Régie Chauny
AppVersion={#AppVersion}
AppVerName=Régie Chauny {#AppVersion}
AppPublisher=LoltonicxD
DefaultDirName={autopf}\RegieChauny
DefaultGroupName=Régie Chauny
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\RegieChauny.exe
OutputDir=..\..\dist
OutputBaseFilename=RegieChauny-Setup
SetupIconFile=..\..\resources\windows\regie.ico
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
Source: "..\..\dist\RegieChauny\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Régie Chauny"; Filename: "{app}\RegieChauny.exe"
Name: "{group}\{cm:UninstallProgram,Régie Chauny}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\Régie Chauny"; Filename: "{app}\RegieChauny.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\RegieChauny.exe"; Description: "{cm:LaunchProgram,Régie Chauny}"; Flags: nowait postinstall skipifsilent
; Après une mise à jour silencieuse lancée depuis le bouton « Mise à jour », on relance Régie Chauny.
Filename: "{app}\RegieChauny.exe"; Flags: nowait skipifnotsilent
