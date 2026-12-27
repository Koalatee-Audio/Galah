; Inno Setup script for the Galah tool installer (GalahLab + GalahStudio).
; Paths/version are supplied by scripts/build-installer.ps1; the defaults below
; allow opening the script directly in the Inno Setup IDE.

#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\build\out"
#endif
#ifndef OutputDir
  #define OutputDir "..\build\installer"
#endif
#ifndef RepoRoot
  #define RepoRoot ".."
#endif

[Setup]
AppId={{6A3E8C4C-4B22-4F4E-9B1D-1D42F07B7A62}
AppName=Galah
AppVersion={#AppVersion}
AppVerName=Galah {#AppVersion}
AppPublisher=Koalatee Audio
AppPublisherURL=https://koalatee.audio
AppSupportURL=https://koalatee.audio
AppUpdatesURL=https://koalatee.audio
DefaultDirName={autopf}\Koalatee Audio\Galah
DefaultGroupName=Koalatee Audio\Galah
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
OutputDir={#OutputDir}
OutputBaseFilename=Galah-Setup-{#AppVersion}
SetupIconFile={#RepoRoot}\src\GalahLab\resources\galah-badge.ico
UninstallDisplayIcon={app}\GalahLab.exe
UninstallDisplayName=Galah
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
CloseApplications=yes

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full"; Description: "Install GalahLab and GalahStudio"
Name: "custom"; Description: "Custom installation"; Flags: iscustom

[Components]
Name: "lab"; Description: "GalahLab - graph editor"; Types: full
Name: "studio"; Description: "GalahStudio - product UI editor"; Types: full

[Tasks]
Name: "desktopicon"; Description: "Create desktop shortcuts"; GroupDescription: "Additional icons:"; Flags: unchecked

[Files]
Source: "{#SourceDir}\GalahLab.exe"; DestDir: "{app}"; Components: lab; Flags: ignoreversion
Source: "{#SourceDir}\GalahStudio.exe"; DestDir: "{app}"; Components: studio; Flags: ignoreversion
Source: "{#RepoRoot}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#RepoRoot}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#RepoRoot}\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#RepoRoot}\LICENSES\*"; DestDir: "{app}\LICENSES"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\GalahLab"; Filename: "{app}\GalahLab.exe"; Components: lab; Comment: "GalahLab graph editor"
Name: "{group}\GalahStudio"; Filename: "{app}\GalahStudio.exe"; Components: studio; Comment: "GalahStudio product UI editor"
Name: "{group}\Uninstall Galah"; Filename: "{uninstallexe}"
Name: "{autodesktop}\GalahLab"; Filename: "{app}\GalahLab.exe"; Components: lab; Tasks: desktopicon
Name: "{autodesktop}\GalahStudio"; Filename: "{app}\GalahStudio.exe"; Components: studio; Tasks: desktopicon

[Run]
Filename: "{app}\GalahLab.exe"; Description: "Launch GalahLab"; Flags: nowait postinstall skipifsilent; Components: lab
Filename: "{app}\GalahStudio.exe"; Description: "Launch GalahStudio"; Flags: nowait postinstall skipifsilent; Components: studio
