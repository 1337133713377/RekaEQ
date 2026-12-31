// Réduction de bruit par réseau de neurones (RNNoise) : clavier, ventilateur, souffle.
#pragma once

#include "Core.h"

#include <memory>

struct DenoiseState;

namespace reka::dsp {

class NoiseReducer {
public:
    NoiseReducer();
    ~NoiseReducer();

    void prepare(double sampleRate);
    void reset();
    // Retard ajouté, en échantillons de la fréquence de l'hôte.
    int latency() const { return latency_; }
    // amount : 0 (son d'origine, retardé) à 1 (tout le bruit retiré). `stereo` faux : la gauche est copiée à droite.
    void process(float& left, float& right, float amount, bool stereo);

private:
    static constexpr int frame = 480; // 10 ms à 48 kHz, imposé par RNNoise

    struct Fir {
        std::vector<float> history;
        int position = 0;
        void prepare(size_t taps);
        void push(float x);
        float run(const std::vector<float>& taps) const;
    };
    struct Channel {
        std::unique_ptr<DenoiseState, void (*)(DenoiseState*)> state{nullptr, nullptr};
        std::array<float, frame> in{}, out{};
        Fir down, up;
    };

    std::array<Channel, 2> channels_;
    std::vector<float> taps_;
    Delay dry_;
    Smooth mix_;
    int factor_ = 1, phase_ = 0, position_ = 0, latency_ = 0;
    bool wasStereo_ = false;
};

} // namespace reka::dsp
