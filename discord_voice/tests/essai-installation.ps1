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
# Un faux moteur : du hasard, avec les deux passages a changer (octets ecrits pour l'essai).
function Octets($hexa) { [byte[]]($hexa -split ' ' | ForEach-Object { [Convert]::ToByte($_, 16) }) }
$hasard = New-Object byte[] 300000
(New-Object Random 7).NextBytes($hasard)
$second = Octets '88 48 10 85 DB 0F 85 E1 01 00 00 4C 8D 6F 34 8B 47 34'
$principal = Octets '85 DB 0F 85 65 01 00 00 4C 8D 6F 34 48 89 F9 E8 01 02 03 04 84 C0 74 0D 83 BE 80 02 00 00 09 0F 8F 39 01 00 00'
[byte[]]$faux = $hasard + $second + (New-Object byte[] 90) + $principal + $hasard
foreach ($d in $dossiers) {
    New-Item -ItemType Directory -Force "$d/node_modules/autre" | Out-Null
    Copy-Item $modele "$d/index.js"
    [IO.File]::WriteAllBytes("$d/discord_voice.node", $faux)
    Set-Content "$d/node_modules/autre/index.js" "// discord_voice.node : pas a toucher"
}
$original = Empreinte $modele
$moteurOriginal = Empreinte "$($dossiers[0])/discord_voice.node"
Lancer
foreach ($d in $dossiers) {
    Verifier "installe : $($d.Substring($base.Length))" ((Test-Path "$d/reka-envoi.js") -and (Get-Content "$d/index.js" -Raw).TrimEnd().EndsWith('.brancher(module.exports);'))
    Verifier 'original garde' ((Empreinte "$d/index.js.avant-reka") -eq $original)
    Verifier 'bibliotheques intactes' (-not (Get-Content "$d/node_modules/autre/index.js" -Raw).Contains('brancher'))
}
$d = $dossiers[0]
$moteur = [IO.File]::ReadAllBytes("$d/discord_voice.node")
$changes = @(0..($faux.Length - 1) | Where-Object { $faux[$_] -ne $moteur[$_] })
Verifier 'moteur : deux sauts changes, rien d''autre' ($moteur.Length -eq $faux.Length -and $changes.Count -eq 4)
Verifier 'moteur : memes destinations' (($moteur[300005..300010] -join ' ') -eq '144 233 225 1 0 0')
Verifier 'moteur d''origine garde' ((Empreinte "$d/discord_voice.node.avant-reka") -eq $moteurOriginal)
[IO.File]::WriteAllBytes("$($dossiers[1])/discord_voice.node", $hasard)
Lancer
Verifier 'moteur inconnu : pas touche' ((Get-Item "$($dossiers[1])/discord_voice.node").Length -eq $hasard.Length)
Verifier 'deux fois : la sauvegarde du moteur reste l''original' ((Empreinte "$d/discord_voice.node.avant-reka") -eq $moteurOriginal)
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
Verifier 'moteur remis comme avant' (((Empreinte "$d/discord_voice.node") -eq $moteurOriginal) -and -not (Test-Path "$d/discord_voice.node.avant-reka"))

# Lecture du format des micros : de faux micros, dans le registre de l'utilisateur. Windows seulement.
if (Test-Path 'HKCU:\Software') {
    $registre = 'HKCU:\Software\reka-essai-' + [guid]::NewGuid().ToString('N')
    function FauxMicro($nom, $etat, $canaux, $frequence) {
        $cle = New-Item -Path "$registre\$nom\Properties" -Force
        New-ItemProperty -Path "$registre\$nom" -Name 'DeviceState' -PropertyType DWord -Value $etat | Out-Null
        $format = [BitConverter]::GetBytes([uint16]65534) + [BitConverter]::GetBytes([uint16]$canaux) + [BitConverter]::GetBytes([uint32]$frequence) + (New-Object byte[] 32)
        [byte[]]$octets = @(65, 0, 0, 0, 1, 0, 0, 0, 40, 0, 0, 0) + $format
        New-ItemProperty -Path $cle.PSPath -Name '{f19f064d-082c-4e27-bc73-6882a1bb8e4c},0' -PropertyType Binary -Value $octets | Out-Null
        New-ItemProperty -Path $cle.PSPath -Name '{a45c254e-df1c-4efd-8020-67d146a850e0},2' -PropertyType String -Value $nom | Out-Null
    }
    try {
        FauxMicro 'bon' 1 2 48000
        FauxMicro 'lent' 268435457 2 44100
        FauxMicro 'seul' 1 1 48000
        FauxMicro 'large' 1 8 48000
        FauxMicro 'debranche' 4 1 48000
        $sortie = & $shell -NoProfile -ExecutionPolicy Bypass -File $script -Verifier -Micros $registre | Out-String
        Write-Host $sortie
        Verifier 'micro stereo reconnu' ($sortie -match 'bon .*2 canal.*parfait')
        Verifier 'mauvaise frequence signalee' ($sortie -match 'lent .*44100 Hz -> stereo, mais')
        Verifier 'micro mono signale' ($sortie -match 'seul .*MONO')
        Verifier '8 canaux signales' ($sortie -match 'large .*a mettre sur 2')
        Verifier 'micro debranche ignore' ($sortie -notmatch 'debranche')
    } finally { Remove-Item -Path $registre -Recurse -Force }
    $vrais = & $shell -NoProfile -ExecutionPolicy Bypass -File $script -Verifier | Out-String
    Verifier 'lecture des vrais micros sans erreur' ($LASTEXITCODE -eq 0)
    Write-Host "Vrais micros de cette machine : $vrais"
}

Remove-Item -Recurse -Force $base
if ($echecs) { Write-Host "$echecs echec(s)."; exit 1 }
Write-Host 'Tout passe.'
exit 0
