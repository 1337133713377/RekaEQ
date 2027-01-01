// REKA : qualite de ce que tes amis recoivent sur Discord.
//
// Ce fichier se branche sur le module "discord_voice" deja installe (voir installer.ps1). Il ne contient aucun code
// de Discord : il corrige seulement les options au moment ou elles partent vers le moteur audio.
// ASCII seulement : le fichier est lu tel quel par Discord.
'use strict';

const REGLAGES = {
  // Debit en bits par seconde. 510000 : maximum de l'encodeur Opus. Si tes amis entendent des coupures, essaie 192000.
  debit: 510000,
  // true : la musique seule n'est jamais coupee par la detection de voix. La sensibilite de Discord est alors ignoree :
  // tout son au-dessus de `seuil` est envoye. Sans effet en appuyer-pour-parler.
  musiqueJamaisCoupee: true,
  seuil: -75, // dB
};

// Pertes reseau annoncees a Opus (10 %). Il se prepare alors aux paquets perdus : environ 40 % de degats en moins quand il y
// en a, et aucune difference audible sinon. Mesure a 510 kb/s.
const PERTES = 0.1;

const estObjet = (x) => x !== null && typeof x === 'object' && !Array.isArray(x);
const possede = (objet, cle) => Object.prototype.hasOwnProperty.call(objet, cle);

// Detection de voix de Discord. En automatique, elle ne laisse passer que ce qui ressemble a de la parole.
function ameliorerDetection(options) {
  const sortie = {...options};
  if (typeof sortie.vadAutoThreshold === 'number') sortie.vadAutoThreshold = -1; // negatif : seuil fixe
  if (typeof sortie.vadAutoThreshold === 'boolean') sortie.vadAutoThreshold = false;
  if (typeof sortie.vadUseKrisp === 'boolean') sortie.vadUseKrisp = false;
  if (typeof sortie.vadThreshold === 'number') sortie.vadThreshold = Math.min(sortie.vadThreshold, REGLAGES.seuil);
  // En dizaines de millisecondes : 1 s de marge, pour les silences et les fins de morceau.
  if (typeof sortie.vadTrailing === 'number') sortie.vadTrailing = Math.max(sortie.vadTrailing, 100);
  return sortie;
}

// Options d'une connexion vocale. Travaille sur une copie : l'objet de Discord n'est jamais modifie.
function ameliorerConnexion(options) {
  if (!estObjet(options)) return options;
  const sortie = {...options};

  if (estObjet(sortie.audioEncoder)) {
    sortie.audioEncoder = {
      ...sortie.audioEncoder,
      channels: 2, // stereo : l'encodeur passe alors de lui-meme en mode musique
      freq: 48000, // la seule frequence acceptee pour Opus
      pacsize: 960, // 20 ms
      rate: REGLAGES.debit,
    };
    // Avec la correction d'erreurs, Opus peut passer en mode voix quand le reseau perd des paquets.
    sortie.fec = false;
    sortie.dtx = false; // n'arrete pas l'envoi pendant les passages calmes
    sortie.packetLossRate = PERTES;
  }
  if (possede(sortie, 'fec')) sortie.fec = false;
  if (possede(sortie, 'dtx')) sortie.dtx = false;
  if (possede(sortie, 'packetLossRate')) sortie.packetLossRate = PERTES;

  // Le debit arrive par deux chemins : le second, oublie, remettrait celui du salon pendant l'appel.
  if (sortie.encodingVoiceBitRate > 0) sortie.encodingVoiceBitRate = REGLAGES.debit;
  if (Array.isArray(sortie.streamParameters)) {
    sortie.streamParameters = sortie.streamParameters.map((flux) =>
      estObjet(flux) && flux.type === 'audio' && flux.maxBitrate > 0 ? {...flux, maxBitrate: REGLAGES.debit} : flux,
    );
  }

  if (REGLAGES.musiqueJamaisCoupee && estObjet(sortie.inputModeOptions)) {
    sortie.inputModeOptions = ameliorerDetection(sortie.inputModeOptions);
  }
  return sortie;
}

// Options generales. Un seul de ces traitements suffit a faire passer le micro en mono. Avec un moteur modifie, ils
// peuvent aussi faire planter Discord : ils restent toujours coupes.
const TRAITEMENTS = ['echoCancellation', 'noiseSuppression', 'automaticGainControl', 'noiseCancellation'];

function ameliorerMoteur(options) {
  if (!estObjet(options)) return options;
  const sortie = {...options};
  for (const cle of TRAITEMENTS) {
    if (typeof sortie[cle] === 'boolean') sortie[cle] = false;
  }
  return sortie;
}

// La meme connexion, dont les options sont corrigees au passage.
function emballer(connexion) {
  return new Proxy(connexion, {
    get(cible, cle) {
      const valeur = cible[cle];
      if (typeof valeur !== 'function') return valeur;
      if (cle === 'setTransportOptions') return (options, ...reste) => valeur.call(cible, ameliorerConnexion(options), ...reste);
      return valeur.bind(cible);
    },
  });
}

function brancher(moteur) {
  if (moteur == null || moteur.rekaEnvoi) return; // deja fait
  try {
    const Connexion = moteur.VoiceConnection;
    const generales = moteur.setTransportOptions;
    if (typeof Connexion !== 'function') throw new Error('VoiceConnection introuvable');

    // Discord recent : deux plafonds sur le micro, en canaux (1 = mono) et en frequence. Zero : pas de plafond.
    const plafonds = ['setVoiceChannelCountCap', 'setVoiceSampleRateCap']
      .filter((nom) => typeof moteur[nom] === 'function')
      .map((nom) => {
        const poser = moteur[nom];
        const retirer = () => poser.call(moteur, 0);
        moteur[nom] = retirer;
        return retirer;
      });

    // Le moteur demarre avec l'echo, le bruit et le gain automatique allumes, donc en mono, jusqu'a ce qu'on lui dise le
    // contraire. On le lui dit tout de suite, puis avant chaque appel, sans attendre Discord.
    const garderLaStereo = () => {
      try {
        if (typeof generales === 'function') generales.call(moteur, Object.fromEntries(TRAITEMENTS.map((cle) => [cle, false])));
        plafonds.forEach((retirer) => retirer());
      } catch (erreur) {
        console.error('REKA : traitements non coupes', erreur);
      }
    };
    garderLaStereo();

    // Deux niveaux. Devant index.js : s'il modifie les options, c'est notre copie qu'il touche, jamais l'objet de Discord.
    for (const nom of ['createVoiceConnectionWithOptions', 'createOwnStreamConnectionWithOptions']) {
      const creer = moteur[nom];
      if (typeof creer !== 'function') continue;
      moteur[nom] = (...args) => {
        garderLaStereo();
        return emballer(creer.apply(moteur, args.map(ameliorerConnexion))); // le debit peut deja etre fixe ici
      };
    }
    // Derriere index.js, au plus pres du moteur : notre reglage passe en dernier.
    try {
      moteur.VoiceConnection = function VoiceConnection(...args) {
        return emballer(new Connexion(...args));
      };
    } catch (verrouille) {
      // Propriete en lecture seule : le premier niveau suffit avec un index.js d'origine.
    }
    if (typeof generales === 'function') {
      moteur.setTransportOptions = (options, ...reste) => generales.call(moteur, ameliorerMoteur(options), ...reste);
    }
    moteur.rekaEnvoi = REGLAGES;
    console.log(`REKA : envoi en stereo, ${REGLAGES.debit / 1000} kb/s`);
  } catch (erreur) {
    // Une version de Discord trop differente : Discord marche alors comme d'habitude.
    console.error('REKA : envoi non ameliore', erreur);
  }
}

module.exports = {brancher, ameliorerConnexion, ameliorerMoteur, REGLAGES};
