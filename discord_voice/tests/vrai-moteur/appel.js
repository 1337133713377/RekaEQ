// Passe un appel vocal avec un vrai moteur de Discord, sans Discord : un faux serveur sur cette machine recoit les paquets.
// Lance par essai.js.   appel.js <dossier du module> <micro.wav> <sortie.json> [lien montant en kb/s]
'use strict';
const crypto = require('crypto');
const dgram = require('dgram');
const fs = require('fs');
const Module = require('module');
const path = require('path');

const [, , dossier, micro, sortie, lien] = process.argv;
const DUREE = lien ? 14000 : 7000;
const MODE = 'aead_aes256_gcm_rtpsize';
const cle = crypto.randomBytes(32);
const paquets = [];

// Lien montant limite : ce qui depasse est perdu. Comme un vrai serveur, on annonce les pertes au moteur chaque seconde.
const pertes = []; // par seconde, de 0 a 1
const route = {seau: 0, instant: Date.now(), recus: 0, perdus: 0, avant: {recus: 0, perdus: 0}, numero: 0, rapports: 0};
function passe(taille) {
  const debit = Number(lien) / 8; // octets par milliseconde
  const maintenant = Date.now();
  route.seau = Math.min(debit * 150, route.seau + (maintenant - route.instant) * debit);
  route.instant = maintenant;
  route.recus++;
  if (route.seau < taille) { route.perdus++; return false; }
  route.seau -= taille;
  return true;
}
function annoncerPertes(client) {
  const entete = Buffer.from([0x81, 201, 0, 7, 0, 0, 0, 9]);
  const rapport = Buffer.alloc(24);
  const perte = (route.perdus - route.avant.perdus) / Math.max(1, route.recus - route.avant.recus);
  route.avant = {recus: route.recus, perdus: route.perdus};
  pertes.push(perte);
  rapport.writeUInt32BE(1234, 0);
  rapport[4] = Math.min(255, Math.round(perte * 256));
  rapport.writeUIntBE(route.perdus, 5, 3);
  rapport.writeUInt32BE(route.numero, 8);
  const nonce = Buffer.alloc(12);
  nonce.writeUInt32LE(++route.rapports);
  const c = crypto.createCipheriv('aes-256-gcm', cle, nonce);
  c.setAAD(entete);
  const chiffre = Buffer.concat([c.update(rapport), c.final()]);
  serveur.send(Buffer.concat([entete, chiffre, c.getAuthTag(), nonce.subarray(0, 4)]), client.port, client.address);
}

// Le moteur lit le micro dans un fichier. Le nom de l'option depend de la version.
const charger = Module._extensions['.node'];
Module._extensions['.node'] = (module, fichier) => {
  charger(module, fichier);
  const moteur = module.exports;
  const initialiser = moteur.initialize;
  moteur.initialize = (options) =>
    initialiser.call(moteur, {...options, audioSubsystem: 'standard', useFilesForFakeAudioCapture: micro, useFileForFakeAudioCapture: micro});
};
global.window ??= {};
global.features = {declareSupported() {}};
global.appSettings = {set() {}, get: (cle, defaut) => defaut, getSync: (cle, defaut) => defaut};
const moteur = require(path.resolve(dossier));

const serveur = dgram.createSocket('udp4');
serveur.on('message', (b, client) => {
  if (b.length === 74 && b.readUInt16BE(0) === 1) {
    // « Quelle est mon adresse ? »
    const r = Buffer.alloc(74);
    r.writeUInt16BE(2, 0);
    r.writeUInt16BE(70, 2);
    b.copy(r, 4, 4, 8);
    r.write('127.0.0.1', 8);
    r.writeUInt16BE(client.port, 72);
    serveur.send(r, client.port, client.address);
    return;
  }
  if (b.length < 40 || b[0] >> 6 !== 2 || (b[1] & 127) !== 120) return; // seulement le son
  route.numero = b.readUInt16BE(2);
  if (lien) route.minuterie ??= setInterval(annoncerPertes, 1000, client); // a l'adresse d'ou vient le son
  if (lien && !passe(b.length)) return;
  const extension = (b[0] & 16) !== 0;
  const entete = 12 + 4 * (b[0] & 15) + (extension ? 4 : 0);
  const nonce = Buffer.alloc(12);
  b.copy(nonce, 0, b.length - 4);
  const d = crypto.createDecipheriv('aes-256-gcm', cle, nonce);
  d.setAAD(b.subarray(0, entete));
  d.setAuthTag(b.subarray(b.length - 20, b.length - 4));
  let son = Buffer.concat([d.update(b.subarray(entete, b.length - 20)), d.final()]);
  if (extension) son = son.subarray(4 * b.readUInt16BE(entete - 2));
  if (son.length > 3 && son.some((octet) => octet !== 0)) paquets.push({numero: b.readUInt16BE(2), son: son.toString('base64')});
});

serveur.bind(0, '127.0.0.1', () => {
  // Ce que Discord demande d'habitude : mono, debit du salon, traitements coupes dans les reglages.
  moteur.setTransportOptions({echoCancellation: false, noiseSuppression: false, automaticGainControl: false, noiseCancellation: false});
  const options = {ssrc: 1234, address: '127.0.0.1', port: serveur.address().port, modes: [MODE], experiments: [], streamParameters: []};
  const connexion = moteur.createVoiceConnectionWithOptions('1', options, (erreur) => {
    if (erreur) { console.error(erreur); process.exit(3); }
    const opus = {type: 120, name: 'opus', freq: 48000, pacsize: 960, channels: 1, rate: 64000};
    connexion.setTransportOptions({
      encryptionSettings: {mode: MODE, secretKey: [...cle]},
      audioEncoder: opus,
      audioDecoders: [{...opus, channels: 2, params: {stereo: '1'}}],
      fec: true, packetLossRate: 0.3, encodingVoiceBitRate: 64000,
      inputMode: 1, inputModeOptions: {vadThreshold: -60, vadAutoThreshold: -1, vadUseKrisp: false, vadLeading: 5, vadTrailing: 25},
    });
    connexion.prepareSecureFramesTransition(0, 0, () => {});
    connexion.executeSecureFramesTransition(0, () => {});
    connexion.setSelfMute(false);
    connexion.setSelfDeafen(false);
    // En plein appel, Discord change d'avis.
    setTimeout(() => {
      moteur.setVoiceChannelCountCap?.(1);
      moteur.setVoiceSampleRateCap?.(16000);
      connexion.setTransportOptions({encodingVoiceBitRate: 64000, fec: true});
    }, 1500);
    setTimeout(() => { fs.writeFileSync(sortie, JSON.stringify({paquets, pertes, recus: route.recus})); process.exit(0); }, DUREE);
  });
});
setTimeout(() => { console.error('pas de connexion'); process.exit(2); }, DUREE + 15000);
