// La voix, du micro à Discord : coupe-bas, bruit, porte, timbre, dé-esseur, compresseur, chaleur, limiteur.
#pragma once

#include "Broadcast.h"
#include "Dynamics.h"
#include "Leveler.h"
#include "Matched.h"
#include "NoiseReducer.h"

namespace reka::dsp {

enum class InputMode { Mono, Left, Right, Stereo };

struct VoiceParams {
    InputMode mode = InputMode::Mono;
    float inputDb = 0, lowCutHz = 80, popFilter = 0; // popFilter : 0 à 1
    bool denoiseOn = true;
    float denoise = 0.85f; // 0 à 1
    bool gateOn = true;
    bool gateSpeechOnly = true; // demande l'anti-bruit, qui reconnaît la parole
    float gateDb = -50, gateReleaseMs = 180;
    float lowDb = 0, presenceDb = 0, airDb = 0;
    bool deessOn = true;
    float deess = 0.5f, deessHz = 6000; // 0 à 1
    bool compOn = true;
    float compDb = -24, compRatio = 3, compGainDb = 4, compAttackMs = 6, compReleaseMs = 120, compMix = 1;
    CompStyle compStyle = CompStyle::Voice;
    float warmth = 0; // 0 à 1
    bool radioOn = false;
    float density = 0.7f, body = 0.5f, shine = 0.5f; // 0 à 1
    float powerDb = 6;
    std::array<float, broadcastBands> trimDb{};
    float outputDb = 0, ceilingDb = -2;
};

struct VoiceMeters {
    float gateGain = 1, deessDb = 0, compDb = 0;
    std::array<float, broadcastBands> bandsDb{};
    float voiceDb = silenceDb; // après la porte : ce qu'entendent les autres plugins REKA
};

class VoiceChain {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        noise_.prepare(sampleRate);
        pop_.prepare(sampleRate);
        popAmount_.prepare(sampleRate, 20.0f);
        gate_.prepare(sampleRate);
        comp_.prepare(sampleRate);
        deess_.prepare(sampleRate);
        limiter_.prepare(sampleRate);
        shaper_.prepare();
        input_.prepare(sampleRate, 20.0f);
        output_.prepare(sampleRate, 20.0f);
        drive_.prepare(sampleRate, 20.0f);
        deessAmount_.prepare(sampleRate, 20.0f);
        compMix_.prepare(sampleRate, 20.0f);
        switchFade_.prepare(sampleRate, 4.0f);
        voice_.prepare(sampleRate, 5.0f, 60.0f);
        agc_.prepare(sampleRate);
        for (auto& f : rotator_) f.set(allPass(sampleRate, 200.0, 0.6));
        density_.prepare(sampleRate, voiceTuning);
        bodyHarmonics_.prepare(sampleRate, 70.0, 170.0, 110.0, 520.0);
        shineHarmonics_.prepare(sampleRate, 2500.0, 6500.0, 5500.0, 15000.0);
        for (auto* s : {&agcMix_, &radioMix_, &densityAmount_, &body_, &shine_, &power_}) s->prepare(sampleRate, 25.0f);
        reset();
    }

    void reset() {
        agc_.reset();
        resetRadio();
        noise_.reset();
        pop_.reset();
        gate_.reset();
        comp_.reset();
        deess_.reset();
        limiter_.reset();
        shaper_.reset();
        for (auto& filter : filters_) filter.reset();
        voice_.reset();
        fresh_ = true;
        switchFade_.snap(1.0f);
    }

    int latencyFor(const VoiceParams& p) const { return Oversampler::latency + limiter_.latency() + (p.denoiseOn ? noise_.latency() : 0); }

    void process(float* left, float* right, int count, const VoiceParams& p) {
        if (fresh_) {
            input_.snap(toGain(p.inputDb));
            output_.snap(toGain(p.outputDb + (p.compOn ? p.compGainDb : 0.0f)));
            drive_.snap(p.warmth);
            deessAmount_.snap(p.deessOn ? p.deess : 0.0f);
            compMix_.snap(p.compOn ? p.compMix : 0.0f);
            tone_ = {p.lowCutHz, p.lowDb, p.presenceDb, p.airDb};
            denoising_ = p.denoiseOn;
            agcMix_.snap(p.radioOn ? 1.0f : 0.0f);
            radioMix_.snap(p.radioOn ? 1.0f : 0.0f);
            densityAmount_.snap(p.density);
            body_.snap(p.body);
            shine_.snap(p.shine);
            power_.snap(p.powerDb);
            fresh_ = false;
        }
        const float inputGain = toGain(p.inputDb), outputGain = toGain(p.outputDb + (p.compOn ? p.compGainDb : 0.0f));
        const float ceiling = toGain(p.ceilingDb);
        const bool stereo = p.mode == InputMode::Stereo;
        gate_.set(p.gateDb, p.gateReleaseMs);
        comp_.set(p.compStyle, p.compDb, p.compRatio, p.compAttackMs, p.compReleaseMs);
        deess_.setFrequency(p.deessHz);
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

            pop_.process(l, r, popAmount_.next(p.popFilter));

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

            // Parole reconnue, puis 0,4 s de marge : les fins de mots et les petites hésitations passent.
            if (denoising_ && warm_ == 0) {
                const float speech = noise_.speech();
                if (speech > (talking_ > 0 ? 0.12f : 0.3f)) talking_ = static_cast<int>(rate_ * 0.4);
                else if (talking_ > 0) --talking_;
            } else {
                talking_ = 1; // sans anti-bruit, seul le niveau décide
            }
            const float gate = gate_.next(l, r, !p.gateSpeechOnly || talking_ > 0);
            if (p.gateOn) {
                l *= gate;
                r *= gate;
                meters_.gateGain = std::max(meters_.gateGain, gate);
            }
            const float voice = voice_.next(std::max(std::abs(l), std::abs(r)));
            meters_.voiceDb = std::max(meters_.voiceDb, toDb(voice));

            // Près ou loin du micro, la voix arrive au même niveau dans la suite de la chaîne.
            const float even = toGain(agc_.next(l, r, true, -16.0f, 26.0f, talking_ > 0) * agcMix_.next(p.radioOn ? 1.0f : 0.0f));
            l *= even;
            r *= even;

            for (size_t f = 1; f < filters_.size(); ++f) {
                l = filters_[f].process(0, l);
                r = filters_[f].process(1, r);
            }
            meters_.deessDb = std::max(meters_.deessDb, deess_.process(l, r, deessAmount_.next(p.deessOn ? p.deess : 0.0f)));

            const float reduction = comp_.next(l, r);
            if (p.compOn) meters_.compDb = std::max(meters_.compDb, reduction);
            const float mixed = compMix_.next(p.compOn ? p.compMix : 0.0f); // compression parallèle
            const float gain = (1.0f - mixed + mixed * toGain(-reduction)) * output_.next(outputGain);
            const float drive = drive_.next(p.warmth);
            l *= gain;
            r *= gain;
            radio(l, r, p, i % 32 == 0);
            const float clip = radioMix_.value();
            shaper_.process(l, r, [&](float x) {
                if (clip > 1.0e-4f) x += clip * (softClip(x) - x); // crêtes arrondies : le limiteur n'a presque rien à faire
                return warm(x, drive);
            });
            limiter_.process(l, r, ceiling);
            left[i] = l;
            right[i] = r;
        }
        if (p.radioOn) meters_.bandsDb = density_.gainsDb();
    }

    const VoiceMeters& meters() const { return meters_; }

private:
    void resetRadio() {
        for (auto& f : rotator_) f.reset();
        density_.reset();
        bodyHarmonics_.reset();
        shineHarmonics_.reset();
        bodyShelf_.reset();
        shineShelf_.reset();
    }

    // La chaîne d'une antenne FM : phase, densité sur quatre bandes, corps, brillance, puissance.
    void radio(float& left, float& right, const VoiceParams& p, bool update) {
        const float mix = radioMix_.next(p.radioOn ? 1.0f : 0.0f);
        if (mix < 1.0e-4f) {
            if (onAir_) resetRadio();
            onAir_ = false;
            return;
        }
        onAir_ = true;
        const float body = body_.next(p.body), shine = shine_.next(p.shine);
        if (update) {
            bodyShelf_.set(Coefs::make(FilterType::Bell, rate_, 115.0, 0.8, 7.0 * static_cast<double>(body)));
            shineShelf_.set(Coefs::make(FilterType::HighShelf, rate_, 6000.0, 0.707, 6.0 * static_cast<double>(shine)));
        }
        float l = left, r = right;
        // Une voix a des crêtes bien plus hautes d'un côté que de l'autre. Tourner la phase les équilibre :
        // on gagne du volume sans rien écraser.
        for (auto& f : rotator_) {
            l = f.process(0, l);
            r = f.process(1, r);
        }
        density_.process(l, r, densityAmount_.next(p.density), p.trimDb);
        bodyHarmonics_.process(l, r, 0.6f * body);
        shineHarmonics_.process(l, r, 0.4f * shine);
        const float power = toGain(2.0f + power_.next(p.powerDb)) /* 2 dB : ramène au niveau d'antenne */;
        l = shineShelf_.process(0, bodyShelf_.process(0, l)) * power;
        r = shineShelf_.process(1, bodyShelf_.process(1, r)) * power;
        left += mix * (l - left);
        right += mix * (r - right);
    }

    // Transparent jusqu'à -6 dB, puis arrondi vers 0 dB.
    static float softClip(float x) {
        const float a = std::abs(x);
        return a <= 0.5f ? x : std::copysign(0.5f + 0.5f * std::tanh((a - 0.5f) * 2.0f), x);
    }

    Leveler agc_;
    std::array<Biquad, 4> rotator_;
    MultibandDensity density_;
    Harmonics bodyHarmonics_, shineHarmonics_;
    Biquad bodyShelf_, shineShelf_;
    Smooth agcMix_, radioMix_, densityAmount_, body_, shine_, power_;
    bool onAir_ = false;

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
        filters_[0].set(matched(FilterType::LowCut, rate_, tone_[0], 0.707, 0.0));
        filters_[1].set(matched(FilterType::LowShelf, rate_, 160.0, 0.707, tone_[1]));
        filters_[2].set(matched(FilterType::Bell, rate_, 3500.0, 0.8, tone_[2]));
        filters_[3].set(matched(FilterType::HighShelf, rate_, 9000.0, 0.707, tone_[3]));
    }

    double rate_ = 48000.0;
    NoiseReducer noise_;
    PopFilter pop_;
    Smooth popAmount_;
    Gate gate_;
    Compressor comp_;
    DeEsser deess_;
    Limiter limiter_;
    Oversampler shaper_;
    std::array<Biquad, 4> filters_;
    std::array<float, 4> tone_{};
    Smooth input_, output_, drive_, deessAmount_, compMix_, switchFade_;
    Envelope voice_;
    VoiceMeters meters_;
    int warm_ = 0, talking_ = 0;
    bool denoising_ = true, fresh_ = true;
};

} // namespace reka::dsp
