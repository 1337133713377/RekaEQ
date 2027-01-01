# Installe, met a jour et retire dans une fausse arborescence de Discord. Aucun vrai Discord n'est touche.
$ErrorActionPreference = 'Stop'
$ici = $PSScriptRoot
$script = Join-Path (Split-Path $ici) 'installer.ps1'
$shell = (Get-Process -Id $PID).Path
$base = Join-Path ([IO.Path]::GetTempPath()) ("reka-essai-" + [guid]::NewGuid().ToString('N'))
$echecs = 0
function Verifier($nom, $ok) { if ($ok) { Write-Host "  ok    $nom" } else { Write-Host "  ECHEC $nom"; $script:echecs++ } }
function Lancer { & $shell -NoProfile -ExecutionPolicy Bypass -File $script -Base $base @args | Out-Host; $script:code = $LASTEXITCODE }
function Empreinte($f) { (Get-FileHash -LiteralPath $f).Hash }

Lancer
Verifier 'sans Discord : rien a faire, dit clairement' ($code -eq 1)

$modele = Join-Path $ici 'faux-module/index.js'
$dossiers = "$base/Discord/app-1.0.9174/modules/discord_voice-1/discord_voice", "$base/DiscordCanary/app-1.0.300/modules/discord_voice"
foreach ($d in $dossiers) {
    New-Item -ItemType Directory -Force "$d/node_modules/autre" | Out-Null
    Copy-Item $modele "$d/index.js"
    Set-Content "$d/node_modules/autre/index.js" "// discord_voice.node : pas a toucher"
}
$original = Empreinte $modele
Lancer
foreach ($d in $dossiers) {
    Verifier "installe : $($d.Substring($base.Length))" ((Test-Path "$d/reka-envoi.js") -and (Get-Content "$d/index.js" -Raw).TrimEnd().EndsWith('.brancher(module.exports);'))
    Verifier 'original garde' ((Empreinte "$d/index.js.avant-reka") -eq $original)
    Verifier 'bibliotheques intactes' (-not (Get-Content "$d/node_modules/autre/index.js" -Raw).Contains('brancher'))
}
$d = $dossiers[0]
if (Get-Command node -ErrorAction SilentlyContinue) {
    node (Join-Path $ici 'essai.js') $d | Out-Host
    Verifier 'le module installe passe les essais' ($LASTEXITCODE -eq 0)
}
$un = Empreinte "$d/index.js"
Lancer
Verifier 'deux fois : une seule ligne, sauvegarde intacte' (((Empreinte "$d/index.js") -eq $un) -and ((Empreinte "$d/index.js.avant-reka") -eq $original))

# Ancienne version, qui remplacait tout index.js
Set-Content "$d/index.js" "const VoiceEngine = require('./discord_voice.node'); function ameliorerConnexion() {} module.exports = VoiceEngine;"
Lancer
Verifier "ancienne version remplacee a partir de l'original" ((Empreinte "$d/index.js") -eq $un)

Lancer -Retirer
Verifier 'retire : comme avant' (((Empreinte "$d/index.js") -eq $original) -and -not (Test-Path "$d/reka-envoi.js") -and -not (Test-Path "$d/index.js.avant-reka"))

Remove-Item -Recurse -Force $base
if ($echecs) { Write-Host "$echecs echec(s)."; exit 1 }
Write-Host 'Tout passe.'
exit 0
