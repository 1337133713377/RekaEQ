<p align="center"><img src="assets/reka_mark.png" alt="REKA" width="260"></p>

# REKA Plugins

Trois VST3 pour [REKA](https://github.com/1337133713377/reka) : un micro propre sur Discord, et de la musique dedans qui
s'efface toute seule quand tu parles.

| Plugin | À poser sur | Ce qu'il fait |
| --- | --- | --- |
| **REKA Voice** | ton micro | Anti-bruit, porte, dé-esseur, puis une vraie chaîne **radio FM** |
| **REKA EQ** | n'importe quelle entrée | Égaliseur à huit bandes **dynamiques**, milieu / côtés, pentes jusqu'à 48 dB par octave |
| **REKA Music** | l'entrée d'Apple Music, de Spotify, du navigateur… | **Son XXL** (basses, clarté, densité), et baisse sous ta voix |

![REKA Voice](docs/images/reka-voice.png)

## Installer

Ouvre `REKA-Plugins-Installation.exe` (dans les [releases](https://github.com/1337133713377/RekaEQ/releases)), puis relance REKA : les plugins sont
dans la liste **« + »** de chaque entrée. Ils marchent avec les moteurs **REAPER** et **REKA (intégré)**, et dans tout logiciel
qui charge des VST3 64 bits. Equalizer APO ne lit que le VST2 : ils n'y apparaissent pas.

L'installateur n'est pas signé : si Windows prévient, clique sur **Informations complémentaires**, puis **Exécuter quand même**.

## Mettre de la musique dans ton micro

1. Sur l'entrée **Microphone** : ajoute **REKA Voice**, clique sur **Régler sur ma voix** et parle dix secondes, avec des pauses.
2. Sur l'entrée **Musique** (celle où arrive Apple Music ou Spotify) : ajoute **REKA Music**. La pastille devient verte : il reçoit ta voix.
3. Toujours sur **Musique**, allume l'envoi **Discord**, en plus de **Monitor** pour l'entendre toi-même.

Parle : la musique baisse, puis remonte quand tu te tais.

![REKA Music](docs/images/reka-music.png)

### Le lien voix

REKA Voice annonce le niveau de ta voix sur un **lien**, que REKA Music écoute. Tout est sur le **Lien 1** au départ.
Les trois autres servent si tu as plusieurs micros et que chacun doit baisser une musique différente.

## Régler Discord

Discord prend la musique pour du bruit et l'efface. Dans **Paramètres → Voix et vidéo** :

- **Périphérique d'entrée** : la sortie virtuelle de Voicemeeter qui correspond à l'envoi **Discord** de REKA ;
- **Suppression du bruit** (Krisp) : **aucune**. REKA Voice s'en charge, sur ta voix seulement ;
- **Annulation de l'écho** : désactivée ;
- **Contrôle automatique du gain** : désactivé ;
- **Débit du salon** (⚙ du salon vocal) : au maximum. C'est lui qui décide de la qualité que tes amis entendent : 96 kb/s, ou plus
  si le serveur est boosté ;
- **Sensibilité** : coupe le réglage automatique et mets le curseur tout à gauche, sinon la musique seule ne passe pas.

### Si ton Discord envoie en stéréo

Le dossier [`discord_voice`](discord_voice/README.md) contient un ajout qui le permet, avec ses avertissements.

Les réglages « Discord stéréo » de REKA Music profitent de la largeur et du grave profond, que le mono d'un Discord ordinaire perd.
Ils ne servent que si tes amis reçoivent vraiment de la stéréo : fais-leur écouter un son d'un seul côté pour le vérifier.

Mesuré sur trois morceaux avec le codec de Discord (Opus) :

| | Mono, 64 kb/s, mode voix | Stéréo, mode musique, dès 128 kb/s |
| --- | --- | --- |
| 28 à 45 Hz | -6 dB | intact |
| 45 à 70 Hz | -1,4 dB | intact |
| Largeur stéréo | perdue | intacte |

## Régler sur ma voix

Dans REKA Voice, ce bouton écoute dix secondes de parole normale, puis règle tout seul : le côté où se trouve ton micro, son gain, la
porte, l'anti-bruit, le coupe-bas d'après la hauteur de ta voix, le timbre et le dé-esseur. Fais-le dans tes conditions habituelles,
ventilateur allumé et musique coupée. Choisis d'abord ton style (« Radio FM »…) : un réglage prêt remplace ce qui a été mesuré.

![Compte rendu du réglage automatique](docs/images/reka-voice-reglage.png)

## Le son XXL et la voix radio

**Son XXL** (REKA Music) :

- **Impact** fait claquer les attaques : grosse caisse, caisse claire, percussions ;
- **Sub** crée l'octave sous la basse. Elle s'entend avec un bon casque ou un caisson. Un Discord ordinaire la
  baisse d'environ 6 dB ;
- **Basses** renforce le grave profond ; **Rondeur** ajoute ses harmoniques, qui s'entendent même sur un téléphone ou de petits
  écouteurs, là où le grave profond disparaît ;
- **Clarté** recrée des aigus sur un morceau terne ou compressé ; **Densité** remplit le son sur quatre bandes.

- **Karaoké** efface le chant et garde la basse et la grosse caisse. Il enlève ce qui est au centre du morceau : le résultat dépend du
  mixage, et un enregistrement mono ne s'y prête pas.

« Retour casque : impact maximum » est fait pour s'entendre dans ton casque. Le son part à l'identique sur Monitor et sur Discord.

Dans Apple Music, active aussi **Réglages → Lecture → Lossless** et coupe l'**égalisation du volume** : REKA Music s'en charge.

**Radio** (REKA Voice) met ta voix au même niveau de près ou de loin, équilibre ses crêtes, la compresse sur quatre bandes
(**Densité**), fait ressortir l'attaque des mots (**Impact**), lui donne du grave de proximité (**Corps**), de l'éclat (**Brillance**) et du volume (**Puissance**).

Les quatre barres montrent ce que fait la densité, bande par bande. Glisse une barre pour la monter ou la baisser.

La **porte** réglée sur « Voix seulement » reconnaît la parole : un clavier ou une chaise ne l'ouvrent pas, même forts. Elle a besoin
de l'anti-bruit. L'**anti-pop** retient le souffle des « P » et des « B ».

## Aller plus loin

- **Tes réglages** : dans la liste, « Enregistrer sous... ». Ils servent dans tous tes projets et sont rangés dans
  `%APPDATA%\REKA\Plugins`.
- **Écouter** (REKA EQ), ou Alt + glisser un point : n'entendre qu'une bande, pour trouver ce qui gêne.

- **A / B**, en haut de chaque fenêtre : garde deux versions de tes réglages et compare-les d'un clic.
- **Bandes dynamiques** (REKA EQ) : règle **Dynamique** et **Seuil**, et la bande n'agit que quand il le faut. La courbe orange la
  montre au travail. « Voix pro, dynamique » est un bon départ.
- **Milieu / côtés** (REKA EQ) : traite la voix et la basse sans toucher à l'ampleur, ou l'inverse.
- **Styles du compresseur** (REKA Voice) : **Voix**, **Doux**, **Punch** ou **Serré**. **Mélange** garde une part du son d'origine.

Réglé sur de vraies voix et de vrais morceaux passés dans Opus, le codec de Discord. Mesuré par les tests à 48 kHz : courbe de l'égaliseur à moins de 1 dB du modèle analogique jusqu'à 20 kHz, repliement de la
saturation sous -100 dB, vraies crêtes à 0,2 dB du plafond au plus sur un contenu musical.

## Bon à savoir

- **Délai** : l'anti-bruit ajoute 20 ms à ta voix. Sans lui (réglage « Naturel, délai minimum »), REKA Voice ajoute 2,5 ms.
- **Micro d'un seul côté** (carte son) : dans REKA Voice, passe **Mono** sur **Gauche** ou **Droite**.
- **Anti-bruit** : très efficace sur un ventilateur, un clavier ou une pièce bruyante, moins sur un souffle fin et constant. La
  **porte** coupe ce qui reste entre tes phrases.
- **REKA EQ** : double-clic pour ajouter ou retirer une bande, glisser pour la régler, molette pour sa largeur, clic droit pour sa forme.

![REKA EQ](docs/images/reka-eq.png)

## Compiler

CMake 3.24 et un compilateur C++20 (Visual Studio 2022, GCC 13 ou Clang 17). JUCE est téléchargé tout seul.

```bash
cmake -S . -B build
cmake --build build --config Release --parallel
ctest --test-dir build -C Release --output-on-failure
```

Les plugins sont dans `build/bundle`. Le traitement du son (`src/dsp`) et le lien voix (`src/link`) ne dépendent pas de JUCE.
`reka_render` passe un fichier audio dans un plugin, pour l'écouter ou le mesurer sans ouvrir REKA. Un tag `v0.1.0` publie une release avec l'installateur.

## Licences

Les composants tiers sont listés dans [LICENCES-TIERCES.md](LICENCES-TIERCES.md).

**REKA** est développé par **Regrettable** et **Zerka**.
