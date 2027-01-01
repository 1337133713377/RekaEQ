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

// Efface ce qui est au centre du morceau (presque toujours le chant), entre 180 Hz et 9 kHz. La basse et la grosse
// caisse, au centre aussi, restent. Le résultat est mono : en stéréo opposée, il disparaîtrait sur Discord.
class Karaoke {
public:
    void prepare(double sampleRate) {
        low_.set(sampleRate, 180.0);
        high_.set(sampleRate, 9000.0);
        lowAlign_.set(allPass(sampleRate, 9000.0, 0.70710678));
        reset();
    }
    void reset() {
        low_.reset();
        high_.reset();
        lowAlign_.reset();
        sideLevel_ = midLevel_ = 0.0f;
    }
    void process(float& left, float& right, float amount, float coef) {
        float low[2], mid[2], high[2];
        const float input[2] = {left, right};
        for (int ch = 0; ch < 2; ++ch) {
            float rest = 0;
            low_.process(ch, input[ch], low[ch], rest);
            low[ch] = lowAlign_.process(ch, low[ch]);
            high_.process(ch, rest, mid[ch], high[ch]);
        }
        const float centre = 0.5f * (mid[0] + mid[1]), side = 0.5f * (mid[0] - mid[1]);
        midLevel_ = centre * centre + coef * (midLevel_ - centre * centre);
        sideLevel_ = side * side + coef * (sideLevel_ - side * side);
        // L'accompagnement est souvent faible sur les côtés : on le remonte, sans jamais dépasser le morceau d'origine.
        const float gain = std::clamp(0.7f * std::sqrt((midLevel_ + 1.0e-9f) / (sideLevel_ + 1.0e-9f)), 1.0f, 3.0f);
        const float music = side * gain;
        left = low[0] + high[0] + mid[0] + amount * (music - mid[0]);
        right = low[1] + high[1] + mid[1] + amount * (music - mid[1]);
    }

private:
    Crossover low_, high_;
    Biquad lowAlign_;
    float sideLevel_ = 0.0f, midLevel_ = 0.0f;
};

struct MusicParams {
    float karaoke = 0; // 0 à 1
    bool enhanceOn = true;
    float bass = 0, punch = 0, clarity = 0, density = 0, impact = 0, sub = 0; // 0 à 1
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
        karaoke_.prepare(sampleRate);
        karaokeAmount_.prepare(sampleRate, 30.0f);
        karaokeCoef_ = onePole(300.0f, sampleRate);
        subOctave_.prepare(sampleRate);
        clipper_.prepare();
        bassHarmonics_.prepare(sampleRate, 35.0, 110.0, 90.0, 380.0);
        highHarmonics_.prepare(sampleRate, 3500.0, 7500.0, 7000.0, 17000.0);
        monoBass_.set(Coefs::make(FilterType::LowCut, sampleRate, 110.0, 0.707, 0.0));
        for (auto* s : {&enhance_, &bass_, &punch_, &clarity_, &densityAmount_, &impact_, &subAmount_}) s->prepare(sampleRate, 25.0f);
        for (auto* s : {&input_, &output_, &width_, &duckRange_}) s->prepare(sampleRate, 20.0f);
        reset();
    }
    void reset() {
        ducker_.reset();
        leveler_.reset();
        limiter_.reset();
        clipper_.reset();
        cut_.reset();
        resetEnhancer();
        karaoke_.reset();
        carve_.reset();
        duck_ = 0.0f;
        fresh_ = true;
    }
    int latency() const { return Oversampler::latency + limiter_.latency(); }

    // voiceDb : niveau de la voix pendant ce bloc.
    void process(float* left, float* right, int count, const MusicParams& p, float voiceDb) {
        const float in = toGain(p.inputDb), out = toGain(p.outputDb), ceiling = toGain(p.ceilingDb);
        const float range = p.duckOn ? p.duckDb : 0.0f;
        if (fresh_) {
            input_.snap(in);
            output_.snap(out);
            width_.snap(p.width);
            duckRange_.snap(range);
            karaokeAmount_.snap(p.karaoke);
            enhance_.snap(p.enhanceOn ? 1.0f : 0.0f);
            bass_.snap(p.bass);
            punch_.snap(p.punch);
            clarity_.snap(p.clarity);
            densityAmount_.snap(p.density);
            impact_.snap(p.impact);
            subAmount_.snap(p.sub);
            fresh_ = false;
        }
        ducker_.set(p.thresholdDb, p.attackMs, p.holdMs, p.releaseMs);
        cut_.set(Coefs::make(FilterType::LowCut, rate_, p.lowCutHz, 0.707, 0.0));
        meters_ = {};
        for (int i = 0; i < count; ++i) {
            if (i % 32 == 0) carve_.set(Coefs::make(FilterType::Bell, rate_, 2200.0, 0.6, p.duckOn ? -12.0f * p.carve * duck_ : 0.0f));
            const float gain = input_.next(in);
            float l = cut_.process(0, left[i] * gain), r = cut_.process(1, right[i] * gain);
            // Traversé seulement quand il sert : à zéro, le son n'est pas touché du tout.
            const float karaoke = karaokeAmount_.next(p.karaoke);
            if (karaoke > 1.0e-4f) {
                float kl = l, kr = r;
                karaoke_.process(kl, kr, 1.0f, karaokeCoef_);
                l += karaoke * (kl - l);
                r += karaoke * (kr - r);
            }
            const float level = leveler_.next(l, r, p.levelOn, p.targetLufs);
            const float g1 = toGain(level); // au même volume pour tous les morceaux avant d'enrichir le son
            l *= g1;
            r *= g1;
            enhance(l, r, p, i % 32 == 0);
            duck_ = ducker_.next(voiceDb);
            l = carve_.process(0, l);
            r = carve_.process(1, r);
            const float reduction = duck_ * duckRange_.next(range);
            const float g = toGain(-reduction) * output_.next(out);
            const float mid = 0.5f * (l + r) * g, side = 0.5f * (l - r) * g * width_.next(p.width);
            l = mid + side;
            r = mid - side;
            // Une crête isolée (grosse caisse) est arrondie ici : le limiteur, lui, aurait baissé tout le morceau avec elle.
            const float clip = enhance_.value(), scale = 1.0f / ceiling;
            clipper_.process(l, r, [&](float x) { return clip < 1.0e-4f ? x : x + clip * (softClip(x * scale, 0.65f) * ceiling - x); });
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
        subOctave_.reset();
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
            // Une cloche et non un plateau : un Discord ordinaire affaiblit tout sous 60 Hz, y pousser gâcherait du volume.
            sub_.set(matched(FilterType::Bell, rate_, 72.0, 0.75, 9.0 * static_cast<double>(bass)));
            air_.set(matched(FilterType::HighShelf, rate_, 6000.0, 0.6, 8.0 * static_cast<double>(clarity)));
        }
        float l = left, r = right;
        density_.process(l, r, densityAmount_.next(p.density), p.trimDb, impact_.next(p.impact));
        // Basses au centre : elles gardent toute leur force quand Discord passe le micro en mono.
        const float mid = 0.5f * (l + r), side = monoBass_.process(0, 0.5f * (l - r));
        l = mid + side;
        r = mid - side;
        const float below = 1.6f * subAmount_.next(p.sub) * subOctave_.next(mid);
        l += below;
        r += below;
        bassHarmonics_.process(l, r, 1.2f * punch);
        highHarmonics_.process(l, r, 0.7f * clarity);
        l = air_.process(0, sub_.process(0, l));
        r = air_.process(1, sub_.process(1, r));
        left += mix * (l - left);
        right += mix * (r - right);
    }

    Karaoke karaoke_;
    Smooth karaokeAmount_;
    float karaokeCoef_ = 0.0f;
    MultibandDensity density_;
    SubOctave subOctave_;
    Oversampler clipper_;
    Harmonics bassHarmonics_, highHarmonics_;
    Biquad monoBass_, sub_, air_;
    Smooth enhance_, bass_, punch_, clarity_, densityAmount_, impact_, subAmount_;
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
