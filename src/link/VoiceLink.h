// Lien voix : REKA Voice annonce le niveau de la voix, REKA Music et REKA Deck le lisent pour baisser la musique.
//
// Les hôtes de REKA n'ont pas de sidechain d'une strip à l'autre. Le niveau passe donc par quelques octets de
// mémoire partagée, sans verrou : cela marche d'un plugin à l'autre, même si REAPER les isole dans des processus.
#pragma once

#include <atomic>
#include <cstdint>

namespace reka {

class VoiceLink {
public:
    static constexpr int channels = 4;

    VoiceLink();

    // Thread audio. Si deux voix utilisent le même lien, la plus forte l'emporte.
    void publish(int channel, float levelDb);
    // Thread audio. -120 dB si personne n'a parlé sur ce lien depuis 150 ms.
    float read(int channel) const;
    // Vrai si un REKA Voice est actif sur ce lien, même silencieux.
    bool isAlive(int channel) const;

private:
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
    std::atomic<std::uint64_t>* slots_ = nullptr;
    std::uint16_t id_ = 0;
};

} // namespace reka
