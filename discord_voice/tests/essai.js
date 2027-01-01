// node discord_voice/tests/essai.js [dossier d'un module]
// Un faux moteur note ce qu'il recoit, et refuse ce que le vrai refuse. Sans argument : module imite, d'origine puis modifie.
const Module = require('module');
const assert = require('assert');
const path = require('path');
const {execFileSync} = require('child_process');

if (!process.env.ESSAI) {
  const cas = [["Module d'origine", {}], ['Module deja modifie', {MODULE_MODIFIE: '1'}], ['Moteur verrouille', {VERROUILLE: '1'}]];
  for (const [nom, env] of process.argv[2] ? cas.slice(0, 1) : cas) {
    console.log(nom);
    execFileSync(process.execPath, [__filename, ...process.argv.slice(2)], {stdio: 'inherit', env: {...process.env, ESSAI: '1', ...env}});
  }
  process.exit(0);
}

const recu = [];
const reseau = {packetsSent: 0, packetsLost: -1};
// Les minuteries de reka-envoi.js sont declenchees a la main.
const minuteries = new Set();
global.setInterval = (f) => { const m = {f}; minuteries.add(m); return m; };
global.clearInterval = (m) => minuteries.delete(m);
// Un lien qui ne laisse passer que `capacite` bits par seconde, et perd en plus une part de paquets au hasard.
function reseauSimule(auto, secondes, {capacite = Infinity, hasard = 0}) {
  const debits = [];
  for (let t = 0; t < secondes; t += 2) {
    const perte = 1 - Math.min(1, capacite / (auto.actuel + 30000)) * (1 - hasard * (t % 4 ? 0.7 : 1.3));
    auto.suivre(perte);
    debits.push(auto.actuel);
  }
  return debits;
}
const generales = [];
let encodeur = null;
let refus = 0;
class VoiceConnection {
  constructor(...args) { this.args = args; this.muet = null; }
  setTransportOptions(o) {
    assert(this instanceof VoiceConnection, 'this perdu');
    recu.push(o);
    if (o && o.audioEncoder) {
      if (o.audioEncoder.freq !== 48000) return void refus++; // comme l'encodeur Opus de WebRTC
      encodeur = {stereo: o.audioEncoder.channels >= 2, fec: o.fec, dtx: o.dtx};
    }
    return 'ok';
  }
  setSelfMute(m) { this.muet = m; return this.muet; }
  getFilteredStats(filtre, callback) { assert(this instanceof VoiceConnection); callback(JSON.stringify({outbound: {audio: {...reseau}}})); }
  destroy() { return this.args; }
}
const plafonds = {};
const faux = {
  VoiceConnection,
  setVoiceChannelCountCap(n) { assert.strictEqual(this, faux); plafonds.canaux = n; },
  setVoiceSampleRateCap(n) { plafonds.frequence = n; },
  setTransportOptions(o, ...reste) { assert.strictEqual(this, faux); generales.push([o, ...reste]); return 7; },
};
if (process.env.VERROUILLE) Object.defineProperty(faux, 'VoiceConnection', {writable: false});
const charger = Module._load;
Module._load = function (nom, ...a) { return nom === './discord_voice.node' ? faux : charger.call(this, nom, ...a); };

const dossier = path.resolve(process.argv[2] || path.join(__dirname, 'faux-module'));
const moteur = require(dossier);
const reka = require('../reka-envoi.js');
if (!process.argv[2]) { reka.brancher(moteur); reka.brancher(moteur); } // deux fois : sans effet la seconde

// Ce que le vrai moteur a d'allume au demarrage, et qui suffit a le faire passer en mono.
const COUPES = {echoCancellation: false, noiseSuppression: false, automaticGainControl: false, noiseCancellation: false};
const auDemarrage = generales.splice(0);
const plafondsAuDemarrage = {...plafonds};

const discord = Object.freeze({
  audioEncoder: Object.freeze({type: 120, name: 'opus', freq: 48000, pacsize: 960, channels: 1, rate: 64000}),
  audioDecoders: [1], fec: true, packetLossRate: 0.3, encodingVoiceBitRate: 64000, callBitRate: 600000, inputMode: 1,
  inputModeOptions: Object.freeze({vadThreshold: -40, vadAutoThreshold: 3, vadUseKrisp: true, vadLeading: 5, vadTrailing: 25, pttReleaseDelay: 20}),
  streamParameters: Object.freeze([Object.freeze({type: 'audio', rid: '', maxBitrate: 64000}), Object.freeze({type: 'video', maxBitrate: 2500000})]),
});
const figee = Object.freeze({a: 2, streamParameters: Object.freeze([Object.freeze({type: 'audio', maxBitrate: 64000})])});
const c = moteur.createVoiceConnectionWithOptions('1', figee, null);
const avantAppel = generales.splice(0);
const dernier = () => recu[recu.length - 1];

const essais = {
  'traitements coupes des le demarrage, une seule fois': () => assert.deepStrictEqual(auDemarrage, [[COUPES]]),
  'et de nouveau avant chaque appel': () => assert.deepStrictEqual(avantAppel, [[COUPES]]),
  'plafonds de canaux et de frequence toujours leves': () => {
    assert.deepStrictEqual(plafondsAuDemarrage, {canaux: 0, frequence: 0});
    moteur.setVoiceChannelCountCap(1);
    moteur.setVoiceSampleRateCap(16000);
    assert.deepStrictEqual(plafonds, {canaux: 0, frequence: 0});
  },
  'debit auto : 510 kb/s tant que tout passe': () => assert(reseauSimule(new reka.DebitAuto(510000), 600, {}).every((d) => d === 510000)),
  'debit auto : descend en 4 s si la connexion bouche, puis remonte': () => {
    const auto = new reka.DebitAuto(510000);
    assert(reseauSimule(auto, 4, {capacite: 300000}).pop() <= 256000);
    const ensuite = reseauSimule(auto, 120, {capacite: 300000});
    assert(ensuite.filter((d) => d > 270000).length < ensuite.length / 8, 'remonte trop souvent');
    assert.strictEqual(reseauSimule(auto, 300, {}).pop(), 510000);
  },
  'debit auto : pertes au hasard, la qualite reste': () => {
    for (const hasard of [0.05, 0.12]) {
      const debits = reseauSimule(new reka.DebitAuto(510000), 300, {hasard});
      assert(debits.filter((d) => d === 510000).length > 0.9 * debits.length, `${hasard} : ${debits}`);
    }
  },
  'debit auto : branche sur la connexion, arrete avec elle': () => {
    const avant = minuteries.size;
    const appel = moteur.createVoiceConnectionWithOptions('9', {}, null);
    appel.setTransportOptions({audioEncoder: {...discord.audioEncoder}});
    appel.setTransportOptions({audioEncoder: {...discord.audioEncoder}});
    assert.strictEqual(minuteries.size, avant + 1);
    const tic = [...minuteries].pop().f;
    tic(); // le serveur n'a encore rien dit
    for (let i = 1; i <= 3; i++) { Object.assign(reseau, {packetsSent: 100 * i, packetsLost: 43 * i}); tic(); }
    assert.strictEqual(dernier().encodingVoiceBitRate, 256000);
    appel.setTransportOptions({encodingVoiceBitRate: 64000});
    assert.strictEqual(dernier().encodingVoiceBitRate, 256000);
    appel.destroy();
    assert.strictEqual(minuteries.size, avant);
  },
  'moteur pas encore pret : aucun plantage': () => {
    const e = console.error; console.error = () => {};
    const pasPret = {VoiceConnection, setTransportOptions() { throw new Error('pas pret'); }, createVoiceConnectionWithOptions: () => new VoiceConnection('2')};
    reka.brancher(pasPret);
    assert.strictEqual(pasPret.createVoiceConnectionWithOptions().setSelfMute(true), true);
    console.error = e;
  },
  'les options figees de Discord passent': () => assert.strictEqual(c.setTransportOptions(discord), 'ok'),
  'encodeur accepte, en stereo, sans correction ni pause': () => assert.deepStrictEqual([refus, encodeur], [0, {stereo: true, fec: false, dtx: false}]),
  'debit au maximum, par les deux chemins': () => {
    assert.strictEqual(dernier().encodingVoiceBitRate, 510000);
    assert.deepStrictEqual(dernier().streamParameters.map((f) => f.maxBitrate), [510000, 2500000]);
  },
  'musique seule jamais coupee': () => assert.deepStrictEqual(dernier().inputModeOptions, {vadThreshold: -75, vadAutoThreshold: -1, vadUseKrisp: false, vadLeading: 5, vadTrailing: 100, pttReleaseDelay: 20}),
  'le reste est intact': () => {
    const o = dernier();
    assert.deepStrictEqual([o.callBitRate, o.inputMode, o.packetLossRate, o.audioDecoders, o.audioEncoder.type, o.audioEncoder.name], [600000, 1, 0.1, [1], 120, 'opus']);
    assert.strictEqual(discord.audioEncoder.channels, 1);
  },
  'option sans rapport : telle quelle': () => { c.setTransportOptions({inputMode: 2}); assert.deepStrictEqual(dernier(), {inputMode: 2}); },
  "changement pendant l'appel : accepte": () => { c.setTransportOptions({audioEncoder: {...discord.audioEncoder}, fec: true}); assert.strictEqual(refus, 0); assert.strictEqual(encodeur.fec, false); },
  'salon qui change de debit : rien ne baisse': () => { c.setTransportOptions({encodingVoiceBitRate: 96000}); assert.deepStrictEqual(dernier(), {encodingVoiceBitRate: 510000}); },
  'traitements de Discord coupes': () => {
    assert.strictEqual(moteur.setTransportOptions({noiseCancellation: true, echoCancellation: true}, 'x'), 7);
    assert.deepStrictEqual(generales.pop(), [{noiseCancellation: false, echoCancellation: false}, 'x']);
    moteur.setTransportOptions({autre: 1});
    assert.deepStrictEqual(generales.pop(), [{autre: 1}]);
  },
  'les autres fonctions marchent': () => {
    assert.strictEqual(c.setSelfMute(true), true);
    assert.deepStrictEqual(c.destroy(), ['1', {a: 2, streamParameters: [{type: 'audio', maxBitrate: 510000}]}, null]);
    if (c.absente) assert.strictEqual(c.absente(() => {}), undefined);
  },
  'valeurs vides sans plantage': () => { for (const v of [undefined, null, 3, 'a', []]) { c.setTransportOptions(v); moteur.setTransportOptions(v); } },
  'moteur inconnu : Discord continue': () => { const e = console.error; console.error = () => {}; reka.brancher({}); reka.brancher(null); console.error = e; },
};
let echecs = 0;
for (const [nom, essai] of Object.entries(essais)) {
  try { essai(); console.log('  ok   ', nom); } catch (e) { echecs++; console.log('  ECHEC', nom, '-', String(e.message).split('\n').slice(0, 12).join(' ')); }
}
console.log(echecs ? `${echecs} echec(s).` : 'Tout passe.');
process.exit(echecs ? 1 : 0);
