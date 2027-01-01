// Mesure ce que le vrai moteur de Discord envoie, avant et apres l'installateur. Windows, ou tout dossier deja pret.
//   node essai.js <version, par exemple 9275> [empreinte SHA-256 du paquet]
//   node essai.js --dossier <module> : mesure seulement
// Aucun fichier de Discord n'est dans ce depot : le module vient de chez Discord, le temps de l'essai.
'use strict';
const {execFileSync} = require('child_process');
const crypto = require('crypto');
const fs = require('fs');
const os = require('os');
const path = require('path');
const zlib = require('zlib');

const F = 48000;
const GAUCHE = [40, 440, 8000];
const DROITE = [60, 1000, 15000];
const travail = fs.mkdtempSync(path.join(os.tmpdir(), 'reka-moteur-'));

function ecrireMicro(fichier) {
  const n = F * 10;
  const b = Buffer.alloc(44 + n * 4);
  b.write('RIFF', 0); b.writeUInt32LE(36 + n * 4, 4); b.write('WAVEfmt ', 8); b.writeUInt32LE(16, 16);
  b.writeUInt16LE(1, 20); b.writeUInt16LE(2, 22); b.writeUInt32LE(F, 24); b.writeUInt32LE(F * 4, 28);
  b.writeUInt16LE(4, 32); b.writeUInt16LE(16, 34); b.write('data', 36); b.writeUInt32LE(n * 4, 40);
  const son = (notes, i) => Math.round(3276 * notes.reduce((s, f) => s + Math.sin((2 * Math.PI * f * i) / F), 0));
  for (let i = 0; i < n; i++) { b.writeInt16LE(son(GAUCHE, i), 44 + i * 4); b.writeInt16LE(son(DROITE, i), 46 + i * 4); }
  fs.writeFileSync(fichier, b);
}

// Niveau d'une note, en dB par rapport a ce qui est entre dans le micro. Sur une seconde pile.
function niveau(canal, f) {
  let re = 0, im = 0;
  for (let i = 0; i < F; i++) { re += canal[i] * Math.cos((2 * Math.PI * f * i) / F); im += canal[i] * Math.sin((2 * Math.PI * f * i) / F); }
  return 20 * Math.log10((2 * Math.hypot(re, im)) / F / (3276 / 32768) + 1e-9);
}

function appeler(module, nom, ...options) {
  const micro = path.join(travail, 'micro.wav');
  const sortie = path.join(travail, `${nom}.json`);
  ecrireMicro(micro);
  execFileSync(process.env.NODE_ESSAI || process.execPath, [path.join(__dirname, 'appel.js'), module, micro, sortie, ...options], {stdio: 'inherit', timeout: 60000});
  return JSON.parse(fs.readFileSync(sortie));
}

// Lien montant de 200 kb/s : pertes au debut, puis une fois le debit adapte. Sous Windows, la minuterie du faux micro peut tourner
// au ralenti, et le moteur envoie alors moins que son debit : le lien doit rester bien en dessous.
function lienLimite(module) {
  const {pertes, recus} = appeler(module, 'lien', '200');
  const moyenne = (l) => (100 * l.reduce((s, p) => s + p, 0)) / l.length;
  const [debut, fin] = [moyenne(pertes.slice(0, 3)), moyenne(pertes.slice(-4))];
  console.log(`lien de 200 kb/s : ${debut.toFixed(0)} % de pertes au debut, ${fin.toFixed(1)} % ensuite (${Math.round(recus / pertes.length)} paquets par seconde)`);
  return {debut, fin};
}

async function mesurer(module, nom) {
  const paquets = appeler(module, nom).paquets.map((p) => Buffer.from(p.son, 'base64'));
  const {OpusDecoder} = await import('opus-decoder');
  const opus = new OpusDecoder({channels: 2});
  await opus.ready;
  const fin = paquets.slice(-100); // deux dernieres secondes : apres les changements en plein appel
  const {channelData} = opus.decodeFrames(fin.map((p) => new Uint8Array(p)));
  const canaux = channelData.map((c) => c.slice(-F));
  const debit = Math.round((fin.reduce((s, p) => s + p.length, 0) * 8) / (fin.length * 0.02) / 1000);
  const garde = [...GAUCHE.map((f) => [f, niveau(canaux[0], f)]), ...DROITE.map((f) => [f, niveau(canaux[1], f)])];
  const fuite = Math.max(...GAUCHE.map((f) => niveau(canaux[1], f)), ...DROITE.map((f) => niveau(canaux[0], f)));
  console.log(`${nom.padEnd(8)} ${debit} kb/s | ${garde.map(([f, n]) => `${f} Hz ${n.toFixed(1)}`).join(' | ')} dB | d'un cote a l'autre ${fuite.toFixed(1)} dB`);
  return {debit, garde, fuite};
}

async function telecharger(version, empreinte) {
  const url = `https://stable.dl2.discordapp.net/distro/app/stable/win/x64/1.0.${version}/discord_voice/1/full.distro`;
  const reponse = await fetch(url);
  if (!reponse.ok) throw new Error(`${url} : ${reponse.status}`);
  const paquet = Buffer.from(await reponse.arrayBuffer());
  const obtenue = crypto.createHash('sha256').update(paquet).digest('hex');
  if (empreinte && obtenue !== empreinte) throw new Error(`empreinte inattendue : ${obtenue}`);
  fs.writeFileSync(path.join(travail, 'module.tar'), zlib.brotliDecompressSync(paquet));
  const base = path.join(travail, 'local', 'Discord', `app-1.0.${version}`, 'modules', 'discord_voice-1');
  fs.mkdirSync(base, {recursive: true});
  execFileSync('tar', ['-xf', path.join('..', '..', '..', '..', '..', 'module.tar')], {cwd: base});
  const module = path.join(base, 'discord_voice');
  fs.renameSync(path.join(base, 'files'), module);
  return module;
}

(async () => {
  if (process.argv[2] === '--dossier') { await mesurer(path.resolve(process.argv[3]), 'mesure'); lienLimite(path.resolve(process.argv[3])); return; }
  const module = await telecharger(process.argv[2], process.argv[3]);
  const installateur = (...options) =>
    execFileSync(process.env.POWERSHELL || 'powershell', ['-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', path.join(__dirname, '..', '..', 'installer.ps1'), '-Base', path.join(travail, 'local'), ...options], {stdio: 'inherit'});
  execFileSync('python', [path.join(__dirname, 'coquilles.py'), module], {stdio: 'inherit'});
  const original = fs.readFileSync(path.join(module, 'discord_voice.node'));
  await mesurer(module, 'avant');
  installateur();
  const apres = await mesurer(module, 'apres');
  const lien = lienLimite(module);
  installateur('-Retirer');
  const echecs = [];
  if (lien.debut < 20 || lien.fin > 3) echecs.push(`lien limite : ${lien.debut.toFixed(0)} puis ${lien.fin.toFixed(1)} % de pertes`);
  if (apres.debit < 500) echecs.push(`debit ${apres.debit} kb/s`);
  // Le faux micro des anciennes versions est a 16 kHz : rien au-dessus de 8 kHz n'y entre. Un vrai micro est a 48 kHz.
  const ancien = fs.readFileSync(path.join(module, 'index.js'), 'utf8').includes('useFileForFakeAudioCapture');
  for (const [f, n] of apres.garde.filter(([f]) => !ancien || f < 7000)) if (Math.abs(n) > 0.5) echecs.push(`${f} Hz a ${n.toFixed(1)} dB`);
  if (apres.fuite > -50) echecs.push(`fuite ${apres.fuite.toFixed(1)} dB`);
  if (!fs.readFileSync(path.join(module, 'discord_voice.node')).equals(original)) echecs.push("moteur d'origine non remis");
  console.log(echecs.length ? `ECHEC : ${echecs.join(', ')}` : 'Tout passe.');
  process.exitCode = echecs.length ? 1 : 0;
})();
