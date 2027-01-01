# Discord en stéréo et en qualité maximale

Un petit ajout pour le module vocal de Discord sous Windows : tes amis reçoivent ta musique en stéréo, à 510 kb/s, sans que
Discord la coupe ou la déforme. Fait pour aller avec [REKA Voice et REKA Music](../README.md).

> [!WARNING]
> C'est une modification du client Discord, ce que ses conditions d'utilisation interdisent : c'est à toi de voir. Le débit
> dépasse aussi celui du salon. Ce dossier ne contient **aucun fichier de Discord** : l'installateur complète celui qui est déjà
> sur ton PC.

## Ce que ça change

| | Discord normal | Avec cet ajout |
| --- | --- | --- |
| Canaux | mono | stéréo |
| Débit | celui du salon | 510 kb/s, le maximum d'Opus |
| Mode d'Opus | voix | musique |
| Musique sans parler | souvent coupée par la détection de voix | passe toujours |
| Krisp, écho, bruit, gain automatique | allumés au démarrage, puis selon tes réglages | coupés dès le démarrage et avant chaque appel : un seul suffit à repasser en mono |
| Correction d'erreurs et pauses d'envoi | allumées selon les cas | coupées : elles abîment la musique |

Écart moyen entre la musique de départ et ce qui est reçu, simulé avec Opus sur trois morceaux et un mélange voix et musique :

| Pertes réseau | Discord normal | 192 kb/s | 510 kb/s |
| --- | --- | --- | --- |
| 0 % | 2,64 dB | 0,23 dB | 0,02 dB |
| 5 % | 2,77 dB | 0,63 dB | 0,47 dB |
| 12 % | 3,51 dB | 1,40 dB | 1,28 dB |

À 510 kb/s, la largeur de la stéréo ne change pas (écart de 0,00 dB) et la gauche ne fuit pas dans la droite. À 192 kb/s, elle perd au
plus 0,2 dB. En mono, elle disparaît.

Ces chiffres viennent d'une simulation, et les essais d'un faux moteur. Seul un vrai appel dit si tes amis reçoivent la stéréo.

## Installer

1. Quitte Discord complètement : clic droit sur son icône près de l'horloge, **Quitter**.
2. Ouvre **PowerShell** et colle :

```powershell
$d = "$env:TEMP\reka-discord"; New-Item -ItemType Directory -Force $d | Out-Null; foreach ($f in 'installer.ps1', 'reka-envoi.js') { Invoke-WebRequest "https://raw.githubusercontent.com/1337133713377/RekaEQ/HEAD/discord_voice/$f" -OutFile "$d\$f" -UseBasicParsing }; powershell -ExecutionPolicy Bypass -File "$d\installer.ps1"
```

3. Relance Discord.

L'installateur ajoute une ligne à la fin de `index.js`, garde l'original à côté (`index.js.avant-reka`) et ne touche à rien d'autre.
Recommence après une mise à jour de Discord.

**Pour revenir en arrière**, Discord fermé :

```powershell
powershell -ExecutionPolicy Bypass -File "$env:TEMP\reka-discord\installer.ps1" -Retirer
```

## Ton micro doit être en stéréo dans Windows

Discord n'envoie jamais plus de canaux que le micro n'en a. S'il est en mono dans Windows, la stéréo est perdue avant d'arriver ici.
L'installateur affiche donc tes micros et leur format. Pour le revoir plus tard :

```powershell
powershell -ExecutionPolicy Bypass -File "$env:TEMP\reka-discord\installer.ps1" -Verifier
```

Le micro choisi dans Discord (la sortie virtuelle de Voicemeeter) doit afficher **stereo, parfait**. Sinon : `Win+R`, `mmsys.cpl`, onglet
**Enregistrement**, double-clic dessus, **Statistiques avancées**, **2 canaux, 48000 Hz**. Redémarre ensuite Discord. Ton vrai micro peut
rester en mono : seul compte celui choisi dans Discord.

Dans Voicemeeter, la tranche de la musique ne doit pas avoir le bouton **mono** allumé, ni la sortie qui va vers Discord.

## Vérifier avec un ami

Joue [`test-stereo.flac`](test-stereo.flac) sur ton entrée musique, REKA Music éteint. Avec un casque, ton ami doit entendre un bip **à
gauche**, un bip **à droite**, puis un son grave et un son très grave (40 Hz).

- **Les bips sortent des deux côtés** : la stéréo ne passe pas. Vérifie le format du micro ci-dessus, puis que Discord a bien redémarré.
- **Des coupures** : ouvre `reka-envoi.js`, à côté de `index.js`, et mets `debit` à `192000`.

## À savoir

- **Ton micro s'ouvre plus facilement.** En détection de voix, tout son au-dessus de -75 dB est envoyé, quelle que soit la sensibilité
  choisie dans Discord. Garde la porte de REKA Voice allumée, ou passe en appuyer-pour-parler. Pour retrouver la sensibilité de
  Discord, mets `musiqueJamaisCoupee` à `false`.
- **Porte un casque** : sans annulation d'écho, tes amis s'entendraient parler.
- **Voix et musique ensemble** ne doivent pas dépasser le maximum : garde « Baisse sous la voix » allumé dans REKA Music, ou mets le
  **Plafond** à -6 dB dans REKA Voice et REKA Music.
- Si une version de Discord est trop différente, l'ajout se met de côté et Discord marche comme d'habitude.

## Essais

```bash
node discord_voice/tests/essai.js
pwsh discord_voice/tests/essai-installation.ps1
```

`tests/faux-module` imite la forme du module pour les essais. Il est écrit pour ce dépôt.
