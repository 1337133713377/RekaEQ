# Branche reka-envoi.js sur le module vocal de Discord deja installe, ou le retire.
#
#   powershell -ExecutionPolicy Bypass -File installer.ps1            installer ou mettre a jour
#   powershell -ExecutionPolicy Bypass -File installer.ps1 -Retirer   remettre comme avant
#   powershell -ExecutionPolicy Bypass -File installer.ps1 -Verifier  dire seulement si tes micros sont en stereo
#
# Une seule ligne est ajoutee a la fin de index.js. L'original est garde a cote : index.js.avant-reka
param(
    [switch]$Retirer,
    [switch]$Verifier,
    [string]$Base = $env:LOCALAPPDATA,
    [string]$Micros = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Capture'
)
$ErrorActionPreference = 'Stop'
$ligne = "require('./reka-envoi.js').brancher(module.exports);"
$source = Join-Path $PSScriptRoot 'reka-envoi.js'

# Discord envoie autant de canaux que le micro en a dans Windows. S'il est en mono ici, rien ne rattrape la stereo ensuite.
# Lecture seule. Le format est range comme un WAVEFORMATEX, precede d'un petit en-tete.
function Montrer-Micros {
    if (-not (Test-Path -LiteralPath $Micros -ErrorAction SilentlyContinue)) { return }
    $lignes = @()
    $aRegler = $false
    foreach ($cle in Get-ChildItem -LiteralPath $Micros -ErrorAction SilentlyContinue) {
        try {
            if (($cle.GetValue('DeviceState') -band 15) -ne 1) { continue } # branches et actives seulement
            $infos = Get-Item -LiteralPath (Join-Path $cle.PSPath 'Properties')
            $octets = [byte[]]$infos.GetValue('{f19f064d-082c-4e27-bc73-6882a1bb8e4c},0')
            $nom = '{0} ({1})' -f $infos.GetValue('{a45c254e-df1c-4efd-8020-67d146a850e0},2'), $infos.GetValue('{b3f8fa53-0004-438e-9003-51a46e139bfc},6')
            foreach ($debut in 12, 8) {
                if ($octets.Length -lt $debut + 16) { continue }
                $type = [BitConverter]::ToUInt16($octets, $debut)
                $canaux = [BitConverter]::ToUInt16($octets, $debut + 2)
                $frequence = [BitConverter]::ToUInt32($octets, $debut + 4)
                if ($type -notin 1, 3, 65534 -or $canaux -lt 1 -or $canaux -gt 64 -or $frequence -lt 8000 -or $frequence -gt 768000) { continue }
                if ($canaux -eq 2 -and $frequence -eq 48000) { $avis = 'stereo, parfait' }
                elseif ($canaux -eq 2) { $avis = 'stereo, mais mets 48000 Hz' }
                elseif ($canaux -eq 1) { $avis = 'MONO'; $aRegler = $true }
                else { $avis = 'a mettre sur 2 canaux'; $aRegler = $true }
                $lignes += "  $nom : $canaux canal(aux), $frequence Hz -> $avis"
                break
            }
        } catch { continue }
    }
    if ($lignes.Count -eq 0) { return }
    Write-Host ''
    Write-Host 'Tes micros dans Windows. Celui que tu as choisi dans Discord doit etre en stereo :'
    $lignes | ForEach-Object { Write-Host $_ }
    if ($aRegler) {
        Write-Host 'Pour changer : Win+R, mmsys.cpl, onglet Enregistrement, double-clic sur le micro, Statistiques avancees,'
        Write-Host '"2 canaux, 48000 Hz". Un vrai micro en mono n''est pas un probleme : seul compte celui choisi dans Discord.'
    }
}

if ($Verifier) { Montrer-Micros; exit 0 }
if (-not $Retirer -and -not (Test-Path -LiteralPath $source)) { throw "reka-envoi.js doit etre a cote de ce script." }
if (Get-Process -Name 'Discord*' -ErrorAction SilentlyContinue) {
    Write-Host 'Discord est ouvert. Quitte-le completement (icone pres de l''horloge, clic droit, Quitter), puis recommence.'
    exit 1
}

# Discord, PTB et Canary. Le fichier est dans discord_voice-1\discord_voice, ou directement dans discord_voice.
$modules = @(Get-ChildItem -Path "$Base/Discord*/app-*/modules/discord_voice*" -Directory -ErrorAction SilentlyContinue |
    ForEach-Object { Get-ChildItem -LiteralPath $_.FullName -Filter 'index.js' -File -Recurse -Depth 1 } |
    Where-Object { (Get-Content -LiteralPath $_.FullName -Raw) -match 'discord_voice\.node' })
if ($modules.Count -eq 0) {
    Write-Host "Module vocal introuvable dans $Base. Lance Discord une fois et rejoins un salon vocal, puis recommence."
    exit 1
}

foreach ($index in $modules) {
    $dossier = $index.DirectoryName
    $sauvegarde = "$($index.FullName).avant-reka"
    $copie = Join-Path $dossier 'reka-envoi.js'

    if ($Retirer) {
        if (Test-Path -LiteralPath $sauvegarde) {
            Copy-Item -LiteralPath $sauvegarde -Destination $index.FullName -Force
            Remove-Item -LiteralPath $sauvegarde
        }
        if (Test-Path -LiteralPath $copie) { Remove-Item -LiteralPath $copie }
        Write-Host "Retire : $dossier"
        continue
    }

    $texte = Get-Content -LiteralPath $index.FullName -Raw
    # Ancienne version, qui remplacait tout le fichier : on repart de l'original.
    if ($texte -match 'function ameliorerConnexion' -and (Test-Path -LiteralPath $sauvegarde)) {
        Copy-Item -LiteralPath $sauvegarde -Destination $index.FullName -Force
        $texte = Get-Content -LiteralPath $index.FullName -Raw
    }
    if (-not $texte.Contains($ligne)) {
        Copy-Item -LiteralPath $index.FullName -Destination $sauvegarde -Force
        [IO.File]::AppendAllText($index.FullName, "`r`n$ligne`r`n", [Text.Encoding]::ASCII)
    }
    Copy-Item -LiteralPath $source -Destination $copie -Force
    Write-Host "Installe : $dossier"
}
if (-not $Retirer) {
    Montrer-Micros
    Write-Host ''
    Write-Host 'Relance Discord. Apres une mise a jour de Discord, lance ce script a nouveau.'
}
