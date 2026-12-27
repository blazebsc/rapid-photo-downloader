; Inno Setup installer script for the Rapid Photo Downloader C++/Qt6 port.
; Build the staged portable directory first (see bundle_msys2.sh or build_windows.ps1),
; then run:
;   ISCC.exe /DStagedDir="C:\path\to\staged" rpd.iss
#ifndef StagedDir
  #define StagedDir "..\..\dist\win\Rapid Photo Downloader"
#endif
#ifndef AppVersion
  #define AppVersion "0.9.38a1.dev1"
#endif

[Setup]
AppId={{8DBFB490-B20F-49D3-9B7D-2016012D2AA8}
AppName=Rapid Photo Downloader
AppVersion={#AppVersion}
AppPublisher=Damon Lynch
AppPublisherURL=https://damonlynch.net/rapid
AppSupportURL=https://bugs.rapidphotodownloader.com
AppUpdatesURL=https://github.com/damonlynch/rapid-photo-downloader
DefaultDirName={autopf}\Rapid Photo Downloader
DefaultGroupName=Rapid Photo Downloader
DisableProgramGroupPage=yes
LicenseFile=..\..\..\LICENSE
OutputDir=..\..\dist\win
OutputBaseFilename=RapidPhotoDownloader-{#AppVersion}-Windows-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
ArchitecturesInstallIn64BitMode=x64compatible
ArchitecturesAllowed=x64compatible
SetupIconFile=..\..\..\data\icons\256x256\apps\rapid-photo-downloader.png
UninstallDisplayIcon={app}\rapid-photo-downloader.exe

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; GroupDescription: "Additional icons:"

[Files]
Source: "{#StagedDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Rapid Photo Downloader"; Filename: "{app}\rapid-photo-downloader.exe"
Name: "{autodesktop}\Rapid Photo Downloader"; Filename: "{app}\rapid-photo-downloader.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\rapid-photo-downloader.exe"; Description: "Launch Rapid Photo Downloader"; Flags: nowait postinstall skipifsilent

[UninstallDelete]
Type: filesandordirs; Name: "{localappdata}\Rapid Photo Downloader"
