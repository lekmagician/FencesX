; Inno Setup script. CI passes /DAppVersion=x.y.z (from CMakeLists.txt).
#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif

[Setup]
AppId={{6E0B8F3A-2C4D-4F1E-9A7B-FE2C35A10001}
AppName=FencesX
AppVersion={#AppVersion}
AppVerName=FencesX {#AppVersion}
AppPublisher=lekmagician
AppPublisherURL=https://github.com/lekmagician/FencesX
AppUpdatesURL=https://github.com/lekmagician/FencesX/releases
DefaultDirName={localappdata}\Programs\FencesX
DisableDirPage=yes
DisableProgramGroupPage=yes
; per-user install: no admin prompt, and the app can update itself
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\build\installer
OutputBaseFilename=FencesX-Setup
SetupIconFile=..\src\app.ico
UninstallDisplayIcon={app}\FencesX.exe
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=force
RestartApplications=no

[Languages]
Name: "ptbr"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "autostart"; Description: "Iniciar o FencesX com o Windows"

[Files]
Source: "..\build\Release\FencesX.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\FencesX"; Filename: "{app}\FencesX.exe"

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "FencesX"; ValueData: """{app}\FencesX.exe"""; Flags: uninsdeletevalue; Tasks: autostart

[Run]
; also runs after a silent self-update, so the app comes back on its own
Filename: "{app}\FencesX.exe"; Description: "Abrir o FencesX"; Flags: nowait postinstall

[UninstallRun]
Filename: "{sys}\taskkill.exe"; Parameters: "/f /im FencesX.exe"; Flags: runhidden; RunOnceId: "StopFencesX"
; Fence folders (%USERPROFILE%\FencesX) hold the user's files and are never removed.
