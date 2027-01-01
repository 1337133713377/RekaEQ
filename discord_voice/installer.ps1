# Branche reka-envoi.js sur le module vocal de Discord deja installe, ou le retire.
#
#   powershell -ExecutionPolicy Bypass -File installer.ps1            installer ou mettre a jour
#   powershell -ExecutionPolicy Bypass -File installer.ps1 -Retirer   remettre comme avant
#
# Une seule ligne est ajoutee a la fin de index.js. L'original est garde a cote : index.js.avant-reka
param(
    [switch]$Retirer,
    [string]$Base = $env:LOCALAPPDATA
)
$ErrorActionPreference = 'Stop'
$ligne = "require('./reka-envoi.js').brancher(module.exports);"
$source = Join-Path $PSScriptRoot 'reka-envoi.js'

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
if (-not $Retirer) { Write-Host 'Relance Discord. Apres une mise a jour de Discord, lance ce script a nouveau.' }
