// La voix, du micro à Discord : coupe-bas, bruit, porte, timbre, dé-esseur, compresseur, chaleur, limiteur.
#pragma once

#include "Dynamics.h"
#include "NoiseReducer.h"

namespace reka::dsp {

enum class InputMode { Mono, Left, Right, Stereo };

struct VoiceParams {
    InputMode mode = InputMode::Mono;
    float inputDb = 0, lowCutHz = 80;
    bool denoiseOn = true;
    float denoise = 0.85f; // 0 à 1
    bool gateOn = true;
    float gateDb = -50, gateReleaseMs = 180;
    float lowDb = 0, presenceDb = 0, airDb = 0;
    bool deessOn = true;
    float deess = 0.5f; // 0 à 1
    bool compOn = true;
    float compDb = -24, compRatio = 3, compGainDb = 4;
    float warmth = 0; // 0 à 1
    float outputDb = 0, ceilingDb = -2;
};

struct VoiceMeters {
    float gateGain = 1, deessDb = 0, compDb = 0;
    float voiceDb = silenceDb; // après la porte : ce qu'entendent les autres plugins REKA
};

class VoiceChain {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        noise_.prepare(sampleRate);
        gate_.prepare(sampleRate);
        comp_.prepare(sampleRate);
        deess_.prepare(sampleRate);
        limiter_.prepare(sampleRate);
        input_.prepare(sampleRate, 20.0f);
        output_.prepare(sampleRate, 20.0f);
        drive_.prepare(sampleRate, 20.0f);
        deessAmount_.prepare(sampleRate, 20.0f);
        compMix_.prepare(sampleRate, 20.0f);
        switchFade_.prepare(sampleRate, 4.0f);
        voice_.prepare(sampleRate, 5.0f, 60.0f);
        reset();
    }

    void reset() {
        noise_.reset();
        gate_.reset();
        comp_.reset();
        deess_.reset();
        limiter_.reset();
        for (auto& filter : filters_) filter.reset();
        voice_.reset();
        fresh_ = true;
        switchFade_.snap(1.0f);
    }

    int latencyFor(const VoiceParams& p) const { return limiter_.latency() + (p.denoiseOn ? noise_.latency() : 0); }

    void process(float* left, float* right, int count, const VoiceParams& p) {
        if (fresh_) {
            input_.snap(toGain(p.inputDb));
            output_.snap(toGain(p.outputDb + (p.compOn ? p.compGainDb : 0.0f)));
            drive_.snap(p.warmth);
            deessAmount_.snap(p.deessOn ? p.deess : 0.0f);
            compMix_.snap(p.compOn ? 1.0f : 0.0f);
            tone_ = {p.lowCutHz, p.lowDb, p.presenceDb, p.airDb};
            denoising_ = p.denoiseOn;
            fresh_ = false;
        }
        const float inputGain = toGain(p.inputDb), outputGain = toGain(p.outputDb + (p.compOn ? p.compGainDb : 0.0f));
        const float ceiling = toGain(p.ceilingDb);
        const bool stereo = p.mode == InputMode::Stereo;
        gate_.set(p.gateDb, p.gateReleaseMs);
        comp_.set(p.compDb, p.compRatio, 6.0f, 120.0f);
        meters_ = {};
        meters_.gateGain = p.gateOn ? 0.0f : 1.0f;

        for (int i = 0; i < count; ++i) {
            if (i % 32 == 0) updateTone(p, std::min(32, count - i));
            float l = left[i], r = right[i];
            switch (p.mode) {
            case InputMode::Mono: l = r = 0.5f * (l + r); break;
            case InputMode::Left: r = l; break;
            case InputMode::Right: l = r; break;
            case InputMode::Stereo: break;
            }
            const float in = input_.next(inputGain);
            l = filters_[0].process(0, l * in);
            r = filters_[0].process(1, r * in);

            // Allumer ou couper la réduction de bruit change le retard : on passe par un court silence.
            const float fade = switchFade_.next(denoising_ == p.denoiseOn ? 1.0f : 0.0f);
            if (denoising_ != p.denoiseOn && fade < 0.003f) {
                denoising_ = p.denoiseOn;
                if (denoising_) warm_ = noise_.latency();
            }
            if (denoising_) noise_.process(l, r, p.denoise, stereo);
            if (warm_ > 0) { // les tampons contiennent encore l'ancien son
                --warm_;
                switchFade_.snap(0.0f);
            }
            l *= fade;
            r *= fade;

            const float gate = gate_.next(l, r);
            if (p.gateOn) {
                l *= gate;
                r *= gate;
                meters_.gateGain = std::max(meters_.gateGain, gate);
            }
            const float voice = voice_.next(std::max(std::abs(l), std::abs(r)));
            meters_.voiceDb = std::max(meters_.voiceDb, toDb(voice));

            for (size_t f = 1; f < filters_.size(); ++f) {
                l = filters_[f].process(0, l);
                r = filters_[f].process(1, r);
            }
            meters_.deessDb = std::max(meters_.deessDb, deess_.process(l, r, deessAmount_.next(p.deessOn ? p.deess : 0.0f)));

            const float reduction = comp_.next(l, r) * compMix_.next(p.compOn ? 1.0f : 0.0f);
            meters_.compDb = std::max(meters_.compDb, reduction);
            const float gain = toGain(-reduction) * output_.next(outputGain);
            const float drive = drive_.next(p.warmth);
            l = warm(l * gain, drive);
            r = warm(r * gain, drive);
            limiter_.process(l, r, ceiling);
            left[i] = l;
            right[i] = r;
        }
    }

    const VoiceMeters& meters() const { return meters_; }

private:
    // Saturation douce : le gain au repos reste de 1, seules les crêtes s'arrondissent.
    static float warm(float x, float amount) {
        if (amount < 1.0e-4f) return x;
        const float k = 0.3f + 3.2f * amount;
        return x + amount * (std::tanh(k * x) / k - x);
    }

    void updateTone(const VoiceParams& p, int samples) {
        const float coef = onePole(30.0f, rate_ / samples);
        const std::array<float, 4> target{p.lowCutHz, p.lowDb, p.presenceDb, p.airDb};
        for (size_t i = 0; i < 4; ++i) tone_[i] = target[i] + coef * (tone_[i] - target[i]);
        filters_[0].set(Coefs::make(FilterType::LowCut, rate_, tone_[0], 0.707, 0.0));
        filters_[1].set(Coefs::make(FilterType::LowShelf, rate_, 160.0, 0.707, tone_[1]));
        filters_[2].set(Coefs::make(FilterType::Bell, rate_, 3500.0, 0.8, tone_[2]));
        filters_[3].set(Coefs::make(FilterType::HighShelf, rate_, 9000.0, 0.707, tone_[3]));
    }

    double rate_ = 48000.0;
    NoiseReducer noise_;
    Gate gate_;
    Compressor comp_;
    DeEsser deess_;
    Limiter limiter_;
    std::array<Biquad, 4> filters_;
    std::array<float, 4> tone_{};
    Smooth input_, output_, drive_, deessAmount_, compMix_, switchFade_;
    Envelope voice_;
    VoiceMeters meters_;
    int warm_ = 0;
    bool denoising_ = true, fresh_ = true;
};

} // namespace reka::dsp
