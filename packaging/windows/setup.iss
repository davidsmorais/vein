; The installer for Windows. tools/build-setup.ps1 compiles it with Inno Setup 6, and gives it Version,
; Receives Numbers (the version without the part after the dash), Program and Output.
; It installs for one user. Thus it never asks for an administrator, and the program can update itself.

#define Name "VeinExplorer"

[Setup]
AppId={{6E0B6C1B-6C0A-4C53-9D0E-6C2B5E0C7A41}
AppName={#Name}
AppVersion={#Version}
AppVerName={#Name} {#Version}
AppPublisherURL=https://github.com/davidsmorais/vein
VersionInfoVersion={#Numbers}
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\{#Name}
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\{#Name}.exe
SetupIconFile=..\..\win\vein.ico
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
; An open window of the old version receives the folders that are for the new version. See win/core/single_instance.c.
AppMutex=VeinExplorerOpen
Compression=lzma2
SolidCompression=yes
OutputDir={#Output}
OutputBaseFilename={#Name}-{#Version}-setup

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"

[CustomMessages]
en.Command=Add the "vein" command to the PATH (it opens folders from a terminal)
es.Command=Añadir el comando "vein" al PATH (abre carpetas desde una terminal)
ru.Command=Добавить команду "vein" в PATH (открывает папки из терминала)

[Tasks]
Name: "command"; Description: "{cm:Command}"
Name: "desktop"; Description: "{cm:CreateDesktopIcon}"; Flags: unchecked

[Files]
Source: "{#Program}"; DestDir: "{app}"; DestName: "{#Name}.exe"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\{#Name}.exe"
Name: "{autodesktop}\{#Name}"; Filename: "{app}\{#Name}.exe"; Tasks: desktop

[Run]
Filename: "{app}\{#Name}.exe"; Parameters: "--set-up"; Flags: runhidden; Tasks: command
Filename: "{app}\{#Name}.exe"; Description: "{cm:LaunchProgram,{#Name}}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\{#Name}.exe"; Parameters: "--clean-up"; Flags: runhidden; RunOnceId: "CleanUp"

[UninstallDelete]
; The files that updates leave until the next start. See win/setup/update.c.
Type: files; Name: "{app}\{#Name}.exe.*"
