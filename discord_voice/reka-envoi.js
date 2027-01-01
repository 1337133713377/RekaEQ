// REKA : qualite de ce que tes amis recoivent sur Discord.
//
// Ce fichier se branche sur le module "discord_voice" deja installe (voir installer.ps1). Il ne contient aucun code
// de Discord : il corrige seulement les options au moment ou elles partent vers le moteur audio.
// ASCII seulement : le fichier est lu tel quel par Discord.
'use strict';

const REGLAGES = {
  // Debit en bits par seconde. 510000 : maximum de l'encodeur Opus.
  debit: 510000,
  // true : baisse tout seul si ta connexion ne suit pas, puis remonte. Discord, lui, perdrait des paquets sans s'adapter.
  debitAuto: true,
  // true : la musique seule n'est jamais coupee par la detection de voix. La sensibilite de Discord est alors ignoree :
  // tout son au-dessus de `seuil` est envoye. Sans effet en appuyer-pour-parler.
  musiqueJamaisCoupee: true,
  seuil: -75, // dB
};

// Pertes reseau annoncees a Opus (10 %). Il se prepare alors aux paquets perdus : environ 40 % de degats en moins quand il y
// en a, et aucune difference audible sinon. Mesure a 510 kb/s.
const PERTES = 0.1;

// Debit automatique. Recoit la part de paquets perdus toutes les 2 secondes, rend le nouveau debit, ou null.
const PALIERS = [64000, 96000, 128000, 160000, 192000, 256000, 320000, 384000, 510000];
class DebitAuto {
  constructor(maximum) {
    this.maximum = maximum;
    this.actuel = maximum;
    this.precedente = null; // derniere mesure faite a ce debit
    this.depuis = 9; // mesures depuis le dernier changement
    this.calme = 0; // bonnes mesures de suite
    this.patience = 5; // il en faut autant pour remonter d'un palier (10 s), et deux fois plus apres chaque remontee ratee
    this.remontee = false;
    this.avantBaisse = 0; // pertes au moment de la derniere baisse
    this.inutiles = 0; // baisses de suite qui n'ont rien arrange
    this.retour = maximum; // debit d'avant ces baisses inutiles
    this.fond = 0; // pertes qui restent quel que soit le debit : elles ne comptent pas
  }

  changer(debit, remontee) {
    this.actuel = debit;
    this.remontee = remontee;
    this.depuis = 0;
    this.calme = 0;
    this.precedente = null;
    return debit;
  }

  suivre(perte) {
    this.depuis++;
    const moyenne = this.precedente === null ? perte : (perte + this.precedente) / 2;
    this.precedente = this.depuis < 2 ? null : perte; // juste apres un changement, la mesure melange les deux debits
    const hasard = 2 * Math.sqrt((this.fond * (1 - this.fond)) / 200); // ecart normal sur les 200 derniers paquets
    if (perte > this.fond + 0.15 + hasard || moyenne > this.fond + 0.04 + hasard) {
      this.calme = 0;
      if (this.depuis < 2 || this.actuel <= PALIERS[0]) return null; // laisse a la baisse le temps d'agir
      if (this.remontee && this.depuis < 6) {
        this.patience = Math.min(this.patience * 2, 300); // remonte trop tot
        this.inutiles = 0;
      } else if (this.avantBaisse > 0 && this.depuis < 6 && moyenne > 0.4 * this.avantBaisse) {
        // Les pertes ne viennent pas du debit (Wi-Fi brouille, par exemple) : autant garder la qualite.
        if (++this.inutiles >= 2) {
          this.inutiles = 0;
          this.fond = moyenne;
          return this.changer(this.retour, false);
        }
      } else {
        this.inutiles = 0;
        this.retour = this.actuel;
      }
      this.avantBaisse = perte;
      const possible = this.actuel * (1 - perte) * 0.95;
      const plusBas = PALIERS.filter((p) => p < this.actuel);
      return this.changer(plusBas.filter((p) => p <= possible).pop() ?? plusBas[0], false);
    }

    this.fond += 0.1 * (moyenne - this.fond);
    this.calme = moyenne < this.fond + 0.03 ? this.calme + 1 : 0;
    if (this.actuel < this.maximum && this.calme >= this.patience) {
      return this.changer(Math.min(PALIERS.find((p) => p > this.actuel) ?? this.maximum, this.maximum), true);
    }
    return null;
  }
}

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
function ameliorerConnexion(options, debit = REGLAGES.debit) {
  if (!estObjet(options)) return options;
  const sortie = {...options};

  if (estObjet(sortie.audioEncoder)) {
    sortie.audioEncoder = {
      ...sortie.audioEncoder,
      channels: 2, // stereo : l'encodeur passe alors de lui-meme en mode musique
      freq: 48000, // la seule frequence acceptee pour Opus
      pacsize: 960, // 20 ms
      rate: debit,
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
  if (sortie.encodingVoiceBitRate > 0) sortie.encodingVoiceBitRate = debit;
  if (Array.isArray(sortie.streamParameters)) {
    sortie.streamParameters = sortie.streamParameters.map((flux) =>
      estObjet(flux) && flux.type === 'audio' && flux.maxBitrate > 0 ? {...flux, maxBitrate: debit} : flux,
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

// Lit les pertes dans les statistiques du moteur, et adapte le debit de cette connexion.
function surveiller(connexion, auto) {
  let avant = null;
  return setInterval(() => {
    try {
      connexion.getFilteredStats(2, (stats) => { // 2 : ce qui est envoye
        const {outbound} = typeof stats === 'string' ? JSON.parse(stats) : stats;
        const son = outbound?.audio;
        if (!(son?.packetsLost >= 0)) return; // le serveur n'a encore rien dit
        const envoyes = avant ? son.packetsSent - avant.packetsSent : 0;
        const perdus = avant ? son.packetsLost - avant.packetsLost : 0;
        avant = son;
        if (envoyes < 20) return;
        const debit = auto.suivre(Math.min(Math.max(perdus / envoyes, 0), 1));
        if (debit === null) return;
        connexion.setTransportOptions({encodingVoiceBitRate: debit});
        console.log(`REKA : ${debit / 1000} kb/s (${Math.round((100 * perdus) / envoyes)} % de pertes)`);
      });
    } catch (erreur) {
      // Connexion fermee, ou statistiques absentes de cette version : le debit reste ou il est.
    }
  }, 2000);
}

// La meme connexion, dont les options sont corrigees au passage. `surveille` : c'est elle qui adapte le debit.
function emballer(connexion, surveille) {
  const auto = new DebitAuto(REGLAGES.debit);
  let suivi = null;
  return new Proxy(connexion, {
    get(cible, cle) {
      const valeur = cible[cle];
      if (typeof valeur !== 'function') return valeur;
      if (cle === 'setTransportOptions') {
        return (options, ...reste) => {
          if (surveille && suivi === null && options?.audioEncoder && typeof cible.getFilteredStats === 'function') suivi = surveiller(cible, auto);
          return valeur.call(cible, ameliorerConnexion(options, auto.actuel), ...reste);
        };
      }
      if (cle === 'destroy') return (...args) => { clearInterval(suivi); return valeur.apply(cible, args); };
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

    let auPlusPres = false;
    // Deux niveaux. Devant index.js : s'il modifie les options, c'est notre copie qu'il touche, jamais l'objet de Discord.
    for (const nom of ['createVoiceConnectionWithOptions', 'createOwnStreamConnectionWithOptions']) {
      const creer = moteur[nom];
      if (typeof creer !== 'function') continue;
      moteur[nom] = (...args) => {
        garderLaStereo();
        // Le debit peut deja etre fixe ici.
        return emballer(creer.apply(moteur, args.map((option) => ameliorerConnexion(option))), REGLAGES.debitAuto && !auPlusPres);
      };
    }
    // Derriere index.js, au plus pres du moteur : notre reglage passe en dernier.
    try {
      moteur.VoiceConnection = function VoiceConnection(...args) {
        return emballer(new Connexion(...args), REGLAGES.debitAuto);
      };
      auPlusPres = true;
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

module.exports = {brancher, ameliorerConnexion, ameliorerMoteur, DebitAuto, REGLAGES};
