// Imitation minimale d'un module discord_voice, ecrite pour les tests. Rien ne vient de Discord.
// MODULE_MODIFIE=1 : se comporte comme un index.js deja modifie, avec une mauvaise frequence et un debit force.
const VoiceEngine = require('./discord_voice.node');

function bindConnectionInstance(instance) {
  return {
    destroy: () => instance.destroy(),
    setSelfMute: (mute) => instance.setSelfMute(mute),
    getFilteredStats: (filter, callback) => instance.getFilteredStats(filter, callback),
    setTransportOptions: (options) => {
      if (process.env.MODULE_MODIFIE && options && options.audioEncoder) {
        Object.assign(options.audioEncoder, {channels: 2, rate: 48000, freq: 512000}); // modifie l'objet recu
      }
      return instance.setTransportOptions(options);
    },
    absente: (callback) => instance.absente?.(callback),
  };
}

VoiceEngine.createVoiceConnectionWithOptions = function (userId, connectionOptions, onConnectCallback) {
  return bindConnectionInstance(new VoiceEngine.VoiceConnection(userId, connectionOptions, onConnectCallback));
};

module.exports = VoiceEngine;
