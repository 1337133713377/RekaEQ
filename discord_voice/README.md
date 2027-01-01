# Discord en stéréo et en qualité maximale

Un petit ajout pour le module vocal de Discord sous Windows : tes amis reçoivent ta musique en stéréo, à 510 kb/s, sans que
Discord la coupe ou la déforme. Fait pour aller avec [REKA Voice et REKA Music](../README.md).

> [!WARNING]
> C'est une modification du client Discord, ce que ses conditions d'utilisation interdisent : c'est à toi de voir. Le débit
> dépasse aussi celui du salon. Ce dossier ne contient **aucun fichier de Discord** : l'installateur complète celui qui est déjà
> sur ton PC.

## Ce que ça change

Mesuré sur le vrai moteur de Discord, avec une musique en stéréo dans le micro et **tous les traitements coupés dans les réglages** :

| | Discord normal | Avec cet ajout |
| --- | --- | --- |
| Stéréo | aucune : mono | intacte, gauche et droite séparées |
| Basses | plus rien sous 80 Hz (-42 dB à 60 Hz) | intactes dès 20 Hz |
| Aigus | creux de 6 dB à 8 kHz | intacts jusqu'à 18 kHz |
| Débit | celui du salon | 510 kb/s, le maximum d'Opus, ou ce que ta connexion peut passer |
| Mode d'Opus | voix | musique |
| Écart moyen avec la musique d'origine | 4,4 dB | 0,03 dB |
| Musique sans parler | souvent coupée par la détection de voix | passe toujours |

0,03 dB, c'est ce que perd Opus à lui seul : il n'y a plus rien à gagner entre ton micro et tes amis.

## Comment ça marche

- **Le moteur** (`discord_voice.node`) traite toujours le micro, même quand tout est coupé : filtre des basses, découpage en bandes,
  passage en mono. Il sait pourtant s'en passer pour le son du partage d'écran. L'installateur fait prendre ce chemin au micro : deux octets
  changés par endroit, un ou deux endroits selon la version.
- **Les options** (`reka-envoi.js`) : stéréo, 510 kb/s, pas de correction d'erreurs ni de pauses, pas de plafond. Discord peut les changer en
  plein appel : elles sont remises à chaque fois.
- **Le débit s'adapte à ta connexion.** Discord ne le fait pas pour la voix : sur une connexion qui ne monte qu'à 300 kb/s, 43 % du son se
  perdait, sans fin. Ici, le débit descend en 4 secondes environ et plus rien ne se perd (écart avec la musique d'origine : 0,21 dB au lieu de
  2,20). Il remonte dès que ça se libère. Si les pertes ne viennent pas du débit, comme sur un Wi-Fi brouillé, il reste au maximum.
- **Les pertes réseau** sont annoncées à Opus, qui s'y prépare : 44 % de dégâts en moins quand 5 % des paquets se perdent, 34 % en moins à 12 %.

Le moteur est reconnu dans les 16 versions essayées, de 1.0.9174 à 1.0.9275, et dans un moteur déjà modifié à partir de la 9174. Une version
inconnue n'est pas changée, et l'installateur le dit.

## Installer

1. Quitte Discord complètement : clic droit sur son icône près de l'horloge, **Quitter**.
2. [Télécharge le dépôt](https://github.com/1337133713377/RekaEQ/archive/HEAD.zip), extrais tout, ouvre le dossier `discord_voice` et double-clique
   sur **`installer.cmd`**. Il trouve tout seul le module de Discord : rien à copier à la main.
3. Relance Discord.

Ou, sans rien télécharger à la main, dans **PowerShell** :

```powershell
$d = "$env:TEMP\reka-discord"; New-Item -ItemType Directory -Force $d | Out-Null; foreach ($f in 'installer.ps1', 'reka-envoi.js') { Invoke-WebRequest "https://raw.githubusercontent.com/1337133713377/RekaEQ/HEAD/discord_voice/$f" -OutFile "$d\$f" -UseBasicParsing }; powershell -ExecutionPolicy Bypass -File "$d\installer.ps1"
```

L'installateur change `index.js` (une ligne) et `discord_voice.node` (deux à quatre octets), et garde les deux originaux à côté
(`.avant-reka`). La signature de Discord sur le moteur n'est alors plus valable. Recommence après une mise à jour de Discord.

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
- **Des coupures qui durent** : ta connexion perd des paquets quel que soit le débit. Passe du Wi-Fi au câble si tu peux.

## À savoir

- **Ton micro s'ouvre plus facilement.** En détection de voix, tout son au-dessus de -75 dB est envoyé, quelle que soit la sensibilité
  choisie dans Discord. Garde la porte de REKA Voice allumée, ou passe en appuyer-pour-parler. Pour retrouver la sensibilité de
  Discord, mets `musiqueJamaisCoupee` à `false`.
- **Porte un casque** : sans annulation d'écho, tes amis s'entendraient parler.
- **Voix et musique ensemble** ne doivent pas dépasser le maximum : garde « Baisse sous la voix » allumé dans REKA Music, ou mets le
  **Plafond** à -6 dB dans REKA Voice et REKA Music.
- **Krisp, l'annulation d'écho, la réduction de bruit et le gain automatique de Discord ne font plus rien** sur ton micro. C'est REKA Voice
  qui s'en occupe.
- Si une version de Discord est trop différente, l'ajout se met de côté et Discord marche comme d'habitude.

## Essais

```bash
node discord_voice/tests/essai.js
pwsh discord_voice/tests/essai-installation.ps1
```

`tests/faux-module` imite la forme du module pour les essais. Il est écrit pour ce dépôt.

`tests/vrai-moteur` mesure le vrai moteur Windows, avant et après l'installateur. Il le prend chez Discord le temps de l'essai, et passe
l'appel avec un serveur simulé sur la machine : rien ne part sur Internet, et aucun compte n'est utilisé.
