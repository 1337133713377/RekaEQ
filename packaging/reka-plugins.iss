; Installateur Windows. Compilé par la CI : ISCC /DVersion=0.1.0 /DBundle=<dossier des .vst3> packaging\reka-plugins.iss
#ifndef Version
  #define Version "0.1.0"
#endif
#ifndef Bundle
  #define Bundle "..\build\bundle"
#endif

[Setup]
; Ne jamais changer cet identifiant : il relie les mises à jour et la désinstallation.
AppId={{8E0B7C52-5B0F-4C1B-9D53-52454B415650}
AppName=REKA Plugins
AppVersion={#Version}
AppPublisher=Regrettable et Zerka
AppPublisherURL=https://github.com/1337133713377/RekaEQ
DefaultDirName={autopf}\REKA Plugins
DisableDirPage=yes
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=admin
OutputBaseFilename=REKA-Plugins-Installation
SetupIconFile=..\assets\icon.ico
UninstallDisplayName=REKA Plugins
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
; Un plugin ouvert dans REKA ou REAPER ne peut pas être remplacé : l'installateur propose de fermer le programme.
CloseApplications=yes

[Languages]
Name: "fr"; MessagesFile: "compiler:Languages\French.isl"

; REKA Deck a été retiré du bundle : une mise à jour l'enlève aussi.
[InstallDelete]
Type: filesandordirs; Name: "{commoncf64}\VST3\REKA Deck.vst3"

[Files]
Source: "{#Bundle}\*"; DestDir: "{commoncf64}\VST3"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "..\LICENCES-TIERCES.md"; DestDir: "{app}"; Flags: ignoreversion

[Messages]
fr.FinishedLabelNoIcons=Les trois plugins sont installés. Relance REKA : ils apparaissent dans la liste « + » de chaque entrée.
