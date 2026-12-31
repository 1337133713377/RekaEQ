// Égaliseur à huit bandes : filtres accordés sur l'analogique, bandes dynamiques, pentes au choix, milieu / côtés.
#pragma once

#include "Matched.h"

namespace reka::dsp {

inline constexpr int eqBands = 8;

enum class EqChannel { Stereo, Mid, Side };

struct EqBand {
    bool on = false;
    FilterType type = FilterType::Bell;
    float freq = 1000, gainDb = 0, q = 0.71f;
    int slope = 0;                          // coupes : 0 = 12, 1 = 24, 2 = 48 dB par octave
    EqChannel channel = EqChannel::Stereo;
    float rangeDb = 0, thresholdDb = -30;   // dynamique : gain ajouté quand la bande dépasse le seuil
};

struct EqParams {
    std::array<EqBand, eqBands> bands;
    float outputDb = 0;
};

inline bool usesGain(FilterType type) {
    return type == FilterType::Bell || type == FilterType::LowShelf || type == FilterType::HighShelf;
}
inline bool isCut(FilterType type) { return type == FilterType::LowCut || type == FilterType::HighCut; }

// Une bande : un filtre, ou jusqu'à quatre en série pour les coupes raides (Butterworth, le dernier garde la résonance).
struct EqStages {
    std::array<Coefs, 4> coefs;
    int count = 1;

    static EqStages make(const EqBand& b, double rate, double gainDb) {
        static constexpr double q24[] = {0.5412, 1.3066}, q48[] = {0.5098, 0.6013, 0.9000, 2.5629};
        EqStages s;
        const double freq = static_cast<double>(b.freq), q = static_cast<double>(b.q);
        if (!isCut(b.type) || b.slope == 0) {
            s.coefs[0] = matched(b.type, rate, freq, q, gainDb);
            return s;
        }
        s.count = b.slope == 1 ? 2 : 4;
        for (int i = 0; i < s.count; ++i) {
            const double stage = b.slope == 1 ? q24[i] : q48[i];
            s.coefs[static_cast<size_t>(i)] = matched(b.type, rate, freq, i + 1 == s.count ? stage * q / 0.7071 : stage, 0);
        }
        return s;
    }
    double magnitude(double rate, double freq) const {
        double m = 1;
        for (int i = 0; i < count; ++i) m *= coefs[static_cast<size_t>(i)].magnitude(rate, freq);
        return m;
    }
};

class Equalizer {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        output_.prepare(sampleRate, 20.0f);
        for (auto& mix : mixes_) mix.prepare(sampleRate, 8.0f);
        for (auto& e : levels_) e.prepare(sampleRate, 6.0f, 120.0f);
        reset();
    }
    void reset() {
        for (auto& band : filters_)
            for (auto& filter : band) filter.reset();
        for (auto& d : detectors_) d.reset();
        for (auto& e : levels_) e.reset();
        dynamic_ = {};
        fresh_ = true;
    }
    // Gain ajouté en ce moment par la partie dynamique de chaque bande.
    const std::array<float, eqBands>& dynamicDb() const { return dynamic_; }

    void process(float* left, float* right, int count, const EqParams& p) {
        constexpr int step = 16;
        const float out = toGain(p.outputDb);
        if (fresh_) {
            output_.snap(out);
            for (size_t b = 0; b < eqBands; ++b) {
                now_[b] = p.bands[b];
                mixes_[b].snap(p.bands[b].on ? 1.0f : 0.0f);
            }
            fresh_ = false;
        }
        for (int start = 0; start < count; start += step) {
            const int end = std::min(count, start + step);
            const float coef = onePole(20.0f, rate_ / (end - start));
            for (size_t b = 0; b < eqBands; ++b) {
                const auto& want = p.bands[b];
                auto& now = now_[b];
                // Changer de forme : fondu vers le son direct, puis retour.
                const bool same = now.type == want.type && now.slope == want.slope && now.channel == want.channel;
                if (!same && mixes_[b].value() < 0.003f) {
                    now = want;
                    for (auto& f : filters_[b]) f.reset();
                    detectors_[b].reset();
                } else if (same) {
                    now.freq = std::exp(std::log(want.freq) + coef * (std::log(now.freq) - std::log(want.freq)));
                    now.gainDb = want.gainDb + coef * (now.gainDb - want.gainDb);
                    now.q = want.q + coef * (now.q - want.q);
                    now.rangeDb = want.rangeDb + coef * (now.rangeDb - want.rangeDb);
                    now.thresholdDb = want.thresholdDb;
                }
                const float target = want.on && same ? 1.0f : 0.0f;
                if (target == 0.0f && mixes_[b].value() < 1.0e-5f) { // bande éteinte : aucun calcul
                    dynamic_[b] = 0.0f;
                    continue;
                }
                const bool moving = usesGain(now.type) && std::abs(now.rangeDb) > 0.05f;
                if (moving) {
                    const float over = toDb(levels_[b].value()) - now.thresholdDb;
                    const float part = std::clamp(over / 12.0f, 0.0f, 1.0f);
                    const float wanted = now.rangeDb * part * part * (3.0f - 2.0f * part); // entrée et sortie en douceur
                    dynamic_[b] = wanted + onePole(4.0f, rate_ / (end - start)) * (dynamic_[b] - wanted);
                    const auto listen = now.type == FilterType::LowShelf ? FilterType::HighCut : FilterType::LowCut;
                    detectors_[b].set(now.type == FilterType::Bell ? bandPass(now) : Coefs::make(listen, rate_, now.freq, 0.707, 0));
                } else {
                    dynamic_[b] = 0.0f;
                }
                const auto stages = EqStages::make(now, rate_, static_cast<double>(now.gainDb + dynamic_[b]));
                for (int s = 0; s < stages.count; ++s) filters_[b][static_cast<size_t>(s)].set(stages.coefs[static_cast<size_t>(s)]);
                const bool matrix = now.channel != EqChannel::Stereo;
                const bool first = now.channel != EqChannel::Side, second = now.channel != EqChannel::Mid;
                for (int i = start; i < end; ++i) {
                    const float mix = mixes_[b].next(target);
                    float x[2] = {left[i], right[i]};
                    if (matrix) {
                        const float mid = 0.5f * (x[0] + x[1]), side = 0.5f * (x[0] - x[1]);
                        x[0] = mid;
                        x[1] = side;
                    }
                    if (moving) {
                        const float a = first ? std::abs(detectors_[b].process(0, x[0])) : 0.0f, c = second ? std::abs(detectors_[b].process(1, x[1])) : 0.0f;
                        levels_[b].next(std::max(a, c));
                    }
                    for (int ch = 0; ch < 2; ++ch) {
                        if (ch == 0 ? !first : !second) continue;
                        float y = x[ch];
                        for (int s = 0; s < stages.count; ++s) y = filters_[b][static_cast<size_t>(s)].process(ch, y);
                        x[ch] += mix * (y - x[ch]);
                    }
                    left[i] = matrix ? x[0] + x[1] : x[0];
                    right[i] = matrix ? x[0] - x[1] : x[1];
                }
            }
            for (int i = start; i < end; ++i) {
                const float gain = output_.next(out);
                left[i] *= gain;
                right[i] *= gain;
            }
        }
    }

    // Courbe affichée. `extra` : gains dynamiques du moment, ou rien pour la courbe réglée.
    static double responseDb(const EqParams& p, double sampleRate, double freq, const std::array<float, eqBands>* extra = nullptr) {
        double gain = 1.0;
        for (size_t b = 0; b < eqBands; ++b)
            if (p.bands[b].on)
                gain *= EqStages::make(p.bands[b], sampleRate, static_cast<double>(p.bands[b].gainDb + (extra != nullptr ? (*extra)[b] : 0.0f))).magnitude(sampleRate, freq);
        return 20.0 * std::log10(std::max(gain, 1.0e-9)) + static_cast<double>(p.outputDb);
    }

private:
    Coefs bandPass(const EqBand& b) const {
        const double w = 2 * pi * std::min(static_cast<double>(b.freq), rate_ * 0.49) / rate_, alpha = std::sin(w) / (2 * std::max(0.3, static_cast<double>(b.q))), a0 = 1 + alpha;
        return {alpha / a0, 0, -alpha / a0, -2 * std::cos(w) / a0, (1 - alpha) / a0};
    }

    double rate_ = 48000.0;
    std::array<std::array<Biquad, 4>, eqBands> filters_;
    std::array<Biquad, eqBands> detectors_;
    std::array<Envelope, eqBands> levels_;
    std::array<EqBand, eqBands> now_;
    std::array<Smooth, eqBands> mixes_;
    std::array<float, eqBands> dynamic_{};
    Smooth output_;
    bool fresh_ = true;
};

} // namespace reka::dsp
