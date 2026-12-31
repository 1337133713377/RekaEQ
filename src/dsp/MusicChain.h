// La musique, préparée pour passer sous une voix : volume égalisé, place pour la parole, baisse automatique.
#pragma once

#include "Broadcast.h"
#include "Dynamics.h"
#include "Leveler.h"
#include "Matched.h"

namespace reka::dsp {

// Décide de combien baisser la musique, d'après le niveau de la voix.
class Ducker {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        reset();
    }
    void reset() {
        amount_ = 0.0f;
        hold_ = 0;
    }
    void set(float thresholdDb, float attackMs, float holdMs, float releaseMs) {
        threshold_ = thresholdDb;
        // Durées affichées = 90 % du chemin, soit 2,3 constantes de temps.
        attack_ = onePole(attackMs / 2.3f, rate_);
        release_ = onePole(releaseMs / 2.3f, rate_);
        holdSamples_ = static_cast<int>(rate_ * static_cast<double>(holdMs) * 0.001);
    }
    // 0 : musique normale ; 1 : baisse complète.
    float next(float voiceDb) {
        if (voiceDb > threshold_) hold_ = holdSamples_ + 1;
        else if (hold_ > 0) --hold_;
        const float target = hold_ > 0 ? 1.0f : 0.0f;
        amount_ = target + (target > amount_ ? attack_ : release_) * (amount_ - target);
        return amount_;
    }

private:
    double rate_ = 48000.0;
    float threshold_ = -45.0f, attack_ = 0.0f, release_ = 0.0f, amount_ = 0.0f;
    int hold_ = 0, holdSamples_ = 0;
};

struct MusicParams {
    bool enhanceOn = true;
    float bass = 0, punch = 0, clarity = 0, density = 0; // 0 à 1
    std::array<float, broadcastBands> trimDb{};
    float inputDb = 0, lowCutHz = 30;
    bool levelOn = true;
    float targetLufs = -20;
    bool duckOn = true;
    float duckDb = 14, thresholdDb = -45, attackMs = 40, holdMs = 350, releaseMs = 600;
    float carve = 0.4f;  // 0 à 1 : creux dans les médiums pendant la parole
    float width = 1.0f;  // 0 mono, 1 d'origine, 1,5 élargi
    float outputDb = 0, ceilingDb = -2;
};

struct MusicMeters {
    std::array<float, broadcastBands> bandsDb{};
    float duckDb = 0, levelDb = 0, loudness = silenceDb;
};

class MusicChain {
public:
    void prepare(double sampleRate) {
        rate_ = sampleRate;
        ducker_.prepare(sampleRate);
        leveler_.prepare(sampleRate);
        limiter_.prepare(sampleRate);
        density_.prepare(sampleRate, musicTuning);
        bassHarmonics_.prepare(sampleRate, 35.0, 110.0, 90.0, 380.0);
        highHarmonics_.prepare(sampleRate, 3500.0, 7500.0, 7000.0, 17000.0);
        monoBass_.set(Coefs::make(FilterType::LowCut, sampleRate, 110.0, 0.707, 0.0));
        for (auto* s : {&enhance_, &bass_, &punch_, &clarity_, &densityAmount_}) s->prepare(sampleRate, 25.0f);
        for (auto* s : {&input_, &output_, &width_, &duckRange_}) s->prepare(sampleRate, 20.0f);
        reset();
    }
    void reset() {
        ducker_.reset();
        leveler_.reset();
        limiter_.reset();
        cut_.reset();
        resetEnhancer();
        carve_.reset();
        duck_ = 0.0f;
        fresh_ = true;
    }
    // Nouveau morceau : la mesure de volume repart de zéro.
    void restartLeveler() { leveler_.reset(); }
    int latency() const { return limiter_.latency(); }

    // voiceDb : niveau de la voix pendant ce bloc, ou `voice` par échantillon s'il est donné.
    void process(float* left, float* right, int count, const MusicParams& p, float voiceDb, const float* voice = nullptr) {
        const float in = toGain(p.inputDb), out = toGain(p.outputDb), ceiling = toGain(p.ceilingDb);
        const float range = p.duckOn ? p.duckDb : 0.0f;
        if (fresh_) {
            input_.snap(in);
            output_.snap(out);
            width_.snap(p.width);
            duckRange_.snap(range);
            enhance_.snap(p.enhanceOn ? 1.0f : 0.0f);
            bass_.snap(p.bass);
            punch_.snap(p.punch);
            clarity_.snap(p.clarity);
            densityAmount_.snap(p.density);
            fresh_ = false;
        }
        ducker_.set(p.thresholdDb, p.attackMs, p.holdMs, p.releaseMs);
        cut_.set(Coefs::make(FilterType::LowCut, rate_, p.lowCutHz, 0.707, 0.0));
        meters_ = {};
        for (int i = 0; i < count; ++i) {
            if (i % 32 == 0) carve_.set(Coefs::make(FilterType::Bell, rate_, 2200.0, 0.6, p.duckOn ? -12.0f * p.carve * duck_ : 0.0f));
            const float gain = input_.next(in);
            float l = cut_.process(0, left[i] * gain), r = cut_.process(1, right[i] * gain);
            const float level = leveler_.next(l, r, p.levelOn, p.targetLufs);
            const float g1 = toGain(level); // au même volume pour tous les morceaux avant d'enrichir le son
            l *= g1;
            r *= g1;
            enhance(l, r, p, i % 32 == 0);
            duck_ = ducker_.next(voice != nullptr ? std::max(voice[i], voiceDb) : voiceDb);
            l = carve_.process(0, l);
            r = carve_.process(1, r);
            const float reduction = duck_ * duckRange_.next(range);
            const float g = toGain(-reduction) * output_.next(out);
            const float mid = 0.5f * (l + r) * g, side = 0.5f * (l - r) * g * width_.next(p.width);
            l = mid + side;
            r = mid - side;
            limiter_.process(l, r, ceiling);
            meters_.duckDb = reduction;
            meters_.levelDb = level;
            left[i] = l;
            right[i] = r;
        }
        if (p.enhanceOn) meters_.bandsDb = density_.gainsDb();
        meters_.loudness = leveler_.loudness();
    }

    const MusicMeters& meters() const { return meters_; }

private:
    void resetEnhancer() {
        density_.reset();
        bassHarmonics_.reset();
        highHarmonics_.reset();
        for (auto* f : {&monoBass_, &sub_, &air_}) f->reset();
    }

    // « Son XXL ». L'ordre compte : la densité égalise d'abord, les basses et les aigus s'ajoutent sur un son stable.
    void enhance(float& left, float& right, const MusicParams& p, bool update) {
        const float mix = enhance_.next(p.enhanceOn ? 1.0f : 0.0f);
        if (mix < 1.0e-4f) {
            if (enhancing_) resetEnhancer();
            enhancing_ = false;
            return;
        }
        enhancing_ = true;
        const float bass = bass_.next(p.bass), punch = punch_.next(p.punch), clarity = clarity_.next(p.clarity);
        if (update) {
            // Une cloche et non un plateau : Discord coupe sous 60 Hz, y pousser gâcherait du volume.
            sub_.set(matched(FilterType::Bell, rate_, 72.0, 0.75, 9.0 * static_cast<double>(bass)));
            air_.set(matched(FilterType::HighShelf, rate_, 6000.0, 0.6, 8.0 * static_cast<double>(clarity)));
        }
        float l = left, r = right;
        density_.process(l, r, densityAmount_.next(p.density), p.trimDb);
        // Basses au centre : elles gardent toute leur force quand Discord passe le micro en mono.
        const float mid = 0.5f * (l + r), side = monoBass_.process(0, 0.5f * (l - r));
        l = mid + side;
        r = mid - side;
        bassHarmonics_.process(l, r, 1.2f * punch);
        highHarmonics_.process(l, r, 0.7f * clarity);
        l = air_.process(0, sub_.process(0, l));
        r = air_.process(1, sub_.process(1, r));
        left += mix * (l - left);
        right += mix * (r - right);
    }

    MultibandDensity density_;
    Harmonics bassHarmonics_, highHarmonics_;
    Biquad monoBass_, sub_, air_;
    Smooth enhance_, bass_, punch_, clarity_, densityAmount_;
    bool enhancing_ = false;

    double rate_ = 48000.0;
    Ducker ducker_;
    Leveler leveler_;
    Limiter limiter_;
    Biquad cut_, carve_;
    Smooth input_, output_, width_, duckRange_;
    MusicMeters meters_;
    float duck_ = 0.0f;
    bool fresh_ = true;
};

} // namespace reka::dsp
