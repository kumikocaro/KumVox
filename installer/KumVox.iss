; KumVox - instalador de Windows (Inno Setup 6)
;
; Compilar:  ISCC.exe /DBuildDir="<repo>\build-win\KumVox_artefacts\Release" installer\KumVox.iss
; (build_windows.bat y el workflow de GitHub Actions lo hacen automaticamente)

#ifndef AppVersion
  #define AppVersion "0.1.0"
#endif
#ifndef BuildDir
  #define BuildDir "..\build-win\KumVox_artefacts\Release"
#endif

[Setup]
; AppId identifica la instalacion para actualizaciones y desinstalacion: no cambiarlo.
AppId={{04E58F3D-F864-430A-ACE6-BC1DB26E820C}
AppName=KumVox
AppVersion={#AppVersion}
AppVerName=KumVox {#AppVersion}
AppPublisher=KumAmp Audio
DefaultDirName={autopf}\KumVox
DefaultGroupName=KumVox
DisableProgramGroupPage=yes
OutputDir=..\dist
OutputBaseFilename=KumVox-{#AppVersion}-Windows-x64-Setup
Compression=lzma2/max
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
WizardStyle=modern
UninstallDisplayName=KumVox {#AppVersion}
UninstallDisplayIcon={app}\KumVox.exe
MinVersion=10.0
LicenseFile=..\LICENSE

[Languages]
Name: "spanish"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Types]
Name: "full";   Description: "Instalacion completa"
Name: "plugin"; Description: "Solo el plugin VST3"
Name: "custom"; Description: "Personalizada"; Flags: iscustom

[Components]
Name: "vst3";       Description: "Plugin VST3 (para REAPER, Ableton, Cubase, FL Studio...)"; Types: full plugin custom
Name: "standalone"; Description: "Aplicacion independiente (sin DAW)";                      Types: full custom

[Tasks]
Name: "desktopicon"; Description: "Crear acceso directo en el escritorio"; Components: standalone; Flags: unchecked

[Files]
; El VST3 es una carpeta (bundle): va entera a la carpeta estandar de VST3 de 64 bits.
Source: "{#BuildDir}\VST3\KumVox.vst3\*"; DestDir: "{commoncf64}\VST3\KumVox.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs; Components: vst3
Source: "{#BuildDir}\Standalone\KumVox.exe"; DestDir: "{app}"; Flags: ignoreversion; Components: standalone
Source: "..\README.md"; DestDir: "{app}"; DestName: "LEEME.md"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\THIRD_PARTY_NOTICES.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\KumVox";                 Filename: "{app}\KumVox.exe"; Components: standalone
Name: "{group}\Desinstalar KumVox";     Filename: "{uninstallexe}"
Name: "{autodesktop}\KumVox";           Filename: "{app}\KumVox.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\KumVox.exe"; Description: "Abrir KumVox ahora"; Flags: nowait postinstall skipifsilent unchecked; Components: standalone

[UninstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\KumVox.vst3"

[Messages]
spanish.FinishedLabel=KumVox esta instalado.%n%nEl plugin VST3 esta en "C:\Program Files\Common Files\VST3". Si tu DAW no lo muestra, vuelve a escanear los plugins.
