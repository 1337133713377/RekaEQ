// Tests du traitement, sans hôte ni interface. Chaque test mesure un son, pas une valeur interne.
#include "dsp/Equalizer.h"
#include "dsp/MusicChain.h"
#include "dsp/VoiceChain.h"
#include "link/VoiceLink.h"

#include <chrono>
#include <cstdio>
#include <functional>
#include <random>
#include <thread>

using namespace reka::dsp;

static int failures = 0;
#define CHECK(condition)                                                                    \
    do {                                                                                    \
        if (!(condition)) {                                                                 \
            ++failures;                                                                     \
            std::printf("  ECHEC %s:%d  %s\n", __FILE__, __LINE__, #condition);             \
        }                                                                                   \
    } while (false)
#define SHOW(value) std::printf("  %s = %.3f\n", #value, static_cast<double>(value))

using Buffer = std::vector<float>;

static Buffer sine(double rate, double freq, float level, double seconds) {
    Buffer b(static_cast<size_t>(rate * seconds));
    for (size_t i = 0; i < b.size(); ++i) b[i] = level * static_cast<float>(std::sin(2.0 * pi * freq * static_cast<double>(i) / rate));
    return b;
}
static Buffer noise(double rate, float level, double seconds, unsigned seed = 1) {
    std::mt19937 random(seed);
    std::normal_distribution<float> normal(0.0f, level);
    Buffer b(static_cast<size_t>(rate * seconds));
    for (auto& x : b) x = normal(random);
    return b;
}
static float rmsDb(const Buffer& b, size_t from = 0, size_t to = 0) {
    if (to == 0) to = b.size();
    double sum = 0;
    for (size_t i = from; i < to; ++i) sum += static_cast<double>(b[i]) * static_cast<double>(b[i]);
    return static_cast<float>(10.0 * std::log10(sum / static_cast<double>(to - from) + 1e-20));
}
static float peak(const Buffer& b) {
    float p = 0;
    for (float x : b) p = std::max(p, std::abs(x));
    return p;
}
// Passe par blocs de taille inégale, comme un hôte.
static void inBlocks(size_t total, const std::function<void(size_t, int)>& run) {
    const size_t sizes[] = {480, 64, 1, 511, 128};
    for (size_t done = 0, k = 0; done < total; ++k) {
        const size_t n = std::min(total - done, sizes[k % 5]);
        run(done, static_cast<int>(n));
        done += n;
    }
}

static void limiterNeverExceedsCeiling() {
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        Limiter limiter;
        limiter.prepare(rate);
        const float ceiling = toGain(-2.0f);
        auto l = noise(rate, 0.8f, 2.0), r = noise(rate, 0.2f, 2.0, 2);
        l[5000] = 30.0f;
        for (size_t i = 0; i < l.size(); ++i) limiter.process(l[i], r[i], ceiling);
        CHECK(peak(l) <= ceiling);
        CHECK(peak(r) <= ceiling);
    }
    // Sous le plafond : le son sort intact, au retard annoncé près.
    Limiter limiter;
    limiter.prepare(48000);
    const auto in = sine(48000, 440, 0.5f, 0.5);
    auto l = in, r = in;
    float error = 0;
    for (size_t i = 0; i < l.size(); ++i) {
        limiter.process(l[i], r[i], 0.9f);
        if (i >= static_cast<size_t>(limiter.latency())) error = std::max(error, std::abs(l[i] - in[i - static_cast<size_t>(limiter.latency())]));
    }
    CHECK(error < 1.0e-5f);
}

// Somme de sinus modulés : assez proche d'une voix pour que RNNoise la garde.
static Buffer fakeVoice(double rate, double seconds) {
    Buffer b(static_cast<size_t>(rate * seconds));
    for (size_t i = 0; i < b.size(); ++i) {
        const double t = static_cast<double>(i) / rate, f0 = 130.0 + 8.0 * std::sin(2 * pi * 3.0 * t);
        double x = 0;
        for (int h = 1; h < 25; ++h) {
            const double f = f0 * h;
            const double formant = std::exp(-std::pow((f - 600) / 350, 2)) + 0.5 * std::exp(-std::pow((f - 1400) / 400, 2)) + 0.15;
            x += formant / h * std::sin(2 * pi * h * (130.0 * t - 8.0 / (2 * pi * 3.0) * std::cos(2 * pi * 3.0 * t)));
        }
        b[i] = static_cast<float>(0.12 * x * (0.6 + 0.4 * std::sin(2 * pi * 4.0 * t)));
    }
    return b;
}

static void noiseReducerLatencyAndReduction() {
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        NoiseReducer reducer;
        reducer.prepare(rate);
        const auto voice = fakeVoice(rate, 3.0);
        auto l = voice, r = voice;
        for (size_t i = 0; i < l.size(); ++i) reducer.process(l[i], r[i], 1.0f, false);
        // Le retard annoncé doit être le vrai : on cherche le maximum de corrélation autour de lui.
        const int radius = static_cast<int>(rate * 0.0015);
        double best = -1e9;
        int where = 0;
        for (int d = -radius; d <= radius; ++d) {
            double c = 0;
            for (size_t i = static_cast<size_t>(rate); i < static_cast<size_t>(rate * 2.5); i += 3)
                c += static_cast<double>(l[i]) * static_cast<double>(voice[static_cast<size_t>(static_cast<int>(i) - reducer.latency() + d)]);
            if (c > best) best = c, where = d;
        }
        std::printf("  %.0f Hz : retard %d (%.1f ms), ecart %d, voix %.1f dB\n", rate, reducer.latency(), 1000.0 * reducer.latency() / rate, where,
                    static_cast<double>(rmsDb(l, l.size() / 2) - rmsDb(voice, l.size() / 2)));
        CHECK(std::abs(where) <= static_cast<int>(rate / 24000));
        CHECK(rmsDb(l, l.size() / 2) - rmsDb(voice, l.size() / 2) > -4.0f);

        NoiseReducer other;
        other.prepare(rate);
        // Bruit de pièce ou de ventilateur : surtout du grave. (RNNoise reconnaît mal un bruit blanc parfait.)
        auto hiss = noise(rate, 0.02f, 4.0);
        float low = 0;
        const float keep = static_cast<float>(std::exp(-2.0 * pi * 400.0 / rate));
        for (auto& x : hiss) x = low = keep * low + 0.3f * x;
        auto nl = hiss, nr = hiss;
        for (size_t i = 0; i < nl.size(); ++i) other.process(nl[i], nr[i], 1.0f, false);
        const float cut = rmsDb(hiss, hiss.size() / 2) - rmsDb(nl, nl.size() / 2);
        SHOW(cut);
        CHECK(cut > 25.0f);
    }
}

static VoiceParams plainVoice() {
    VoiceParams p;
    p.denoiseOn = p.gateOn = p.deessOn = p.compOn = false;
    return p;
}

static void voiceChainIsTransparentWhenOff() {
    VoiceChain chain;
    chain.prepare(48000);
    auto p = plainVoice();
    const auto in = sine(48000, 1000, 0.25f, 1.0);
    auto l = in, r = in;
    inBlocks(l.size(), [&](size_t at, int n) { chain.process(&l[at], &r[at], n, p); });
    CHECK(std::abs(rmsDb(l, 24000) - rmsDb(in, 24000)) < 0.1f);
    CHECK(chain.latencyFor(p) < 130);
}

static void voiceInputModes() {
    // Micro branché sur une seule entrée de la carte son : « Gauche » le remet au centre, à plein niveau.
    VoiceChain chain;
    chain.prepare(48000);
    auto p = plainVoice();
    p.mode = InputMode::Left;
    auto l = sine(48000, 1000, 0.25f, 1.0);
    const float before = rmsDb(l, 24000);
    Buffer r(l.size(), 0.0f);
    chain.process(l.data(), r.data(), static_cast<int>(l.size()), p);
    CHECK(std::abs(rmsDb(r, 24000) - before) < 0.1f);
}

static void gateClosesAndOpens() {
    VoiceChain chain;
    chain.prepare(48000);
    auto p = plainVoice();
    p.gateOn = true;
    p.gateDb = -40;
    auto quiet = sine(48000, 500, toGain(-55), 1.0);
    auto r = quiet;
    chain.process(quiet.data(), r.data(), 48000, p);
    CHECK(rmsDb(quiet, 24000) < -100.0f);
    CHECK(chain.meters().voiceDb < -100.0f);
    auto loud = sine(48000, 500, toGain(-20), 1.0);
    r = loud;
    chain.process(loud.data(), r.data(), 48000, p);
    CHECK(std::abs(rmsDb(loud, 24000) + 23.0f) < 0.3f);
    CHECK(chain.meters().voiceDb > -26.0f);
}

static void compressorEvensLevels() {
    float out[2];
    for (int k = 0; k < 2; ++k) {
        VoiceChain chain;
        chain.prepare(48000);
        auto p = plainVoice();
        p.compOn = true;
        p.compDb = -30;
        p.compRatio = 4;
        p.compGainDb = 0;
        auto l = sine(48000, 400, toGain(k == 0 ? -22.0f : -10.0f), 1.0), r = l;
        chain.process(l.data(), r.data(), 48000, p);
        out[k] = rmsDb(l, 24000);
    }
    SHOW(out[1] - out[0]); // 12 dB d'écart à l'entrée
    CHECK(out[1] - out[0] < 4.5f && out[1] - out[0] > 2.0f);
}

static void deEsserHitsOnlySibilance() {
    DeEsser deess;
    deess.prepare(48000);
    auto s = noise(48000, 0.1f, 1.0), voice = fakeVoice(48000, 1.0);
    Biquad high;
    high.set(Coefs::make(FilterType::LowCut, 48000, 5000, 0.7, 0));
    for (auto& x : s) x = high.process(0, x);
    const float sBefore = rmsDb(s, 24000), vBefore = rmsDb(voice, 24000);
    auto r = s;
    for (size_t i = 0; i < s.size(); ++i) deess.process(s[i], r[i], 1.0f);
    deess.reset();
    r = voice;
    for (size_t i = 0; i < voice.size(); ++i) deess.process(voice[i], r[i], 1.0f);
    SHOW(sBefore - rmsDb(s, 24000));
    SHOW(vBefore - rmsDb(voice, 24000));
    CHECK(sBefore - rmsDb(s, 24000) > 6.0f);
    CHECK(vBefore - rmsDb(voice, 24000) < 0.5f);
}

// Bascule la réduction de bruit en pleine voix : ni saut, ni dépassement.
static void denoiseToggleDoesNotClick() {
    VoiceChain chain;
    chain.prepare(48000);
    auto p = plainVoice();
    p.denoise = 0;
    auto l = sine(48000, 200, 0.3f, 2.0), r = l;
    inBlocks(l.size(), [&](size_t at, int n) {
        p.denoiseOn = (at / 24000) % 2 == 1;
        chain.process(&l[at], &r[at], n, p);
    });
    float jump = 0;
    for (size_t i = 1; i < l.size(); ++i) jump = std::max(jump, std::abs(l[i] - l[i - 1]));
    SHOW(jump);
    CHECK(jump < 0.02f); // pente d'un sinus de 200 Hz : 0,008
    CHECK(rmsDb(l, l.size() - 4800) > -14.5f);
}

static void duckingFollowsVoice() {
    MusicChain chain;
    chain.prepare(48000);
    MusicParams p;
    p.levelOn = false;
    p.carve = 0;
    p.duckDb = 12;
    auto l = sine(48000, 300, 0.2f, 4.0), r = l;
    const float before = rmsDb(l, 0, 24000);
    inBlocks(l.size(), [&](size_t at, int n) {
        const bool talking = at >= 48000 && at < 96000;
        chain.process(&l[at], &r[at], n, p, talking ? -20.0f : -120.0f);
    });
    CHECK(std::abs(rmsDb(l, 24000, 47000) - before) < 0.2f);
    CHECK(std::abs(rmsDb(l, 72000, 95000) - (before - 12)) < 0.3f);
    CHECK(rmsDb(l, 96000, 110000) < before - 11);              // la pause entre deux mots ne fait pas remonter la musique
    CHECK(std::abs(rmsDb(l, 180000, 192000) - before) < 0.5f); // puis elle revient
}

static void levelerBringsTracksTogether() {
    for (float level : {0.05f, 0.5f}) {
        MusicChain chain;
        chain.prepare(48000);
        MusicParams p;
        p.targetLufs = -20;
        auto l = sine(48000, 1000, level, 8.0), r = l;
        inBlocks(l.size(), [&](size_t at, int n) { chain.process(&l[at], &r[at], n, p, -120.0f); });
        // Un sinus de 1 kHz identique à gauche et à droite : LUFS = RMS d'un canal + 3 dB.
        SHOW(rmsDb(l, 6 * 48000));
        CHECK(std::abs(rmsDb(l, 6 * 48000) + 3.0f + 20.0f) < 0.7f);
    }
    // Repère de la norme : 1 kHz à 0 dBFS sur un seul canal vaut -3,01 LUFS.
    Leveler leveler;
    leveler.prepare(48000);
    for (float x : sine(48000, 997, 1.0f, 4.0)) leveler.next(x, 0.0f, false, 0);
    SHOW(leveler.loudness());
    CHECK(std::abs(leveler.loudness() + 3.01f) < 0.15f);
}

static void equalizerMatchesItsCurve() {
    EqParams p;
    p.bands[0] = {true, FilterType::LowCut, 100, 0, 0.71f};
    p.bands[2] = {true, FilterType::Bell, 1000, 6, 1.0f};
    p.bands[5] = {true, FilterType::HighShelf, 8000, -5, 0.7f};
    for (double f : {50.0, 200.0, 1000.0, 3000.0, 12000.0}) {
        Equalizer eq;
        eq.prepare(48000);
        auto l = sine(48000, f, 0.1f, 1.0), r = l;
        const float before = rmsDb(l, 24000);
        inBlocks(l.size(), [&](size_t at, int n) { eq.process(&l[at], &r[at], n, p); });
        CHECK(std::abs(static_cast<double>(rmsDb(l, 24000) - before) - Equalizer::responseDb(p, 48000, f)) < 0.05);
    }
    CHECK(std::abs(Equalizer::responseDb(p, 48000, 1000) - 6.0) < 0.3);
}

// Énergie autour d'une fréquence, en dB (Goertzel).
static float at(const Buffer& b, double freq, size_t from) {
    double re = 0, im = 0;
    for (size_t i = from; i < b.size(); ++i) {
        const double w = 2 * pi * freq * static_cast<double>(i) / 48000.0;
        re += static_cast<double>(b[i]) * std::cos(w);
        im += static_cast<double>(b[i]) * std::sin(w);
    }
    return static_cast<float>(20 * std::log10(2 * std::sqrt(re * re + im * im) / static_cast<double>(b.size() - from) + 1e-12));
}
static float lufs(const Buffer& l, const Buffer& r) {
    Leveler meter;
    meter.prepare(48000);
    for (size_t i = 0; i < l.size(); ++i) meter.next(l[i], r[i], false, 0);
    return meter.loudness();
}

static void densityRebuildsTheSignal() {
    // À zéro, les quatre bandes se recollent sans creux ni bosse.
    for (double f : {40.0, 110.0, 300.0, 700.0, 2000.0, 5000.0, 12000.0}) {
        MultibandDensity density;
        density.prepare(48000, musicTuning);
        auto l = sine(48000, f, 0.2f, 1.0), r = l;
        const float before = rmsDb(l, 24000);
        for (size_t i = 0; i < l.size(); ++i) density.process(l[i], r[i], 0.0f, {});
        CHECK(std::abs(rmsDb(l, 24000) - before) < 0.1f);
    }
}

static void musicBassAndClarity() {
    // Un morceau pauvre : basse de 55 Hz timide, médiums, presque rien au-dessus de 7 kHz.
    const auto song = [] {
        auto b = sine(48000, 55, 0.05f, 6.0);
        const auto mid = sine(48000, 600, 0.12f, 6.0), high = sine(48000, 4500, 0.03f, 6.0);
        for (size_t i = 0; i < b.size(); ++i) b[i] += mid[i] + high[i];
        return b;
    };
    Buffer out[2];
    for (int k = 0; k < 2; ++k) {
        MusicChain chain;
        chain.prepare(48000);
        MusicParams p;
        p.enhanceOn = k == 1;
        p.bass = 0.6f;
        p.punch = 0.6f;
        p.clarity = 0.5f;
        p.density = 0.4f;
        p.impact = p.sub = 0.5f;
        out[k] = song();
        auto r = out[k];
        inBlocks(r.size(), [&](size_t pos, int n) { chain.process(&out[k][pos], &r[pos], n, p, -120.0f); });
        CHECK(peak(out[k]) <= toGain(-2.0f));
    }
    const auto gain = [&](double f) { return at(out[1], f, 144000) - at(out[0], f, 144000); };
    SHOW(gain(55));
    SHOW(gain(600));
    SHOW(at(out[1], 110, 144000) - at(out[1], 55, 144000));
    SHOW(at(out[1], 9000, 144000));
    CHECK(gain(55) - gain(600) > 5.0f);                                  // plus de basses, par rapport au reste
    CHECK(at(out[1], 110, 144000) > at(out[1], 55, 144000) - 22.0f);     // harmonique audible sur de petits écouteurs
    CHECK(at(out[0], 110, 144000) < at(out[0], 55, 144000) - 60.0f);     // absente au départ
    CHECK(at(out[1], 9000, 144000) > at(out[0], 9000, 144000) + 30.0f);  // aigus recréés
}

static void levelerHoldsDuringPauses() {
    Leveler leveler;
    leveler.prepare(48000);
    float gain = 0;
    for (float x : sine(48000, 1000, 0.1f, 6.0)) gain = leveler.next(x, x, true, -20);
    const float before = gain;
    SHOW(before);
    for (int i = 0; i < 48000 * 10; ++i) gain = leveler.next(0, 0, true, -20);
    SHOW(gain);
    CHECK(std::abs(gain - before) < 0.3f); // dix secondes de silence : le gain n'a pas bougé
}

// Écart entre les syllabes fortes et faibles : 90e et 10e centiles du niveau sur 40 ms.
static float syllableRange(const Buffer& b) {
    std::vector<float> levels;
    for (size_t i = 96000; i + 1920 <= b.size(); i += 1920) levels.push_back(rmsDb(b, i, i + 1920));
    std::sort(levels.begin(), levels.end());
    return levels[levels.size() * 9 / 10] - levels[levels.size() / 10];
}

static void radioVoiceIsDenseAndSteady() {
    float loud[2], rangeIn = 0, rangeOut = 0;
    for (int k = 0; k < 2; ++k) {
        VoiceChain chain;
        chain.prepare(48000);
        VoiceParams p;
        p.radioOn = true;
        p.impact = 0; // ici, la densité seule : l'impact creuse volontairement les écarts
        p.denoiseOn = false;
        auto l = fakeVoice(48000, 8.0);
        for (auto& x : l) x *= k == 0 ? 0.25f : 1.0f; // loin du micro, puis collé dessus : 12 dB d'écart
        rangeIn = syllableRange(l);
        auto r = l;
        inBlocks(l.size(), [&](size_t pos, int n) { chain.process(&l[pos], &r[pos], n, p); });
        CHECK(peak(l) <= toGain(-2.0f));
        rangeOut = syllableRange(l);
        l.erase(l.begin(), l.begin() + 48000 * 4);
        r = l;
        loud[k] = lufs(l, r);
    }
    SHOW(loud[0]);
    SHOW(loud[1]);
    SHOW(rangeIn);
    SHOW(rangeOut);
    CHECK(std::abs(loud[1] - loud[0]) < 1.5f);
    CHECK(loud[1] > -17.0f && loud[1] < -9.0f);
    CHECK(rangeOut < rangeIn * 0.7f);
}

static void voiceLinkCarriesLevel() {
    reka::VoiceLink voice, second, music;
    using namespace std::chrono_literals;
    std::this_thread::sleep_for(200ms);
    CHECK(!music.isAlive(3));
    voice.publish(3, -18.5f);
    CHECK(std::abs(music.read(3) + 18.5f) < 0.02f);
    second.publish(3, -60.0f); // une seconde voix plus faible n'efface pas la première
    CHECK(std::abs(music.read(3) + 18.5f) < 0.02f);
    second.publish(3, -10.0f);
    CHECK(std::abs(music.read(3) + 10.0f) < 0.02f);
    CHECK(music.read(2) < -119.0f);
    std::this_thread::sleep_for(200ms);
    CHECK(music.read(3) < -119.0f); // plugin retiré : la musique remonte
}

// Crête réelle, mesurée à part : interpolation ×16 sur 129 points.
static float truePeakDb(const Buffer& b, size_t from) {
    double best = 0;
    for (size_t i = from + 64; i + 64 < b.size(); ++i) {
        if (std::abs(b[i]) < 0.3f) continue;
        for (int p = -8; p < 8; ++p) {
            double sum = 0;
            for (int k = -64; k <= 64; ++k) {
                const double t = p / 16.0 - k;
                sum += static_cast<double>(b[static_cast<size_t>(static_cast<int>(i) + k)]) * (std::abs(t) < 1e-9 ? 1.0 : std::sin(pi * t) / (pi * t)) * (0.5 + 0.5 * std::cos(pi * t / 65));
            }
            best = std::max(best, std::abs(sum));
        }
    }
    return static_cast<float>(20 * std::log10(best));
}

static void limiterHoldsTruePeaks() {
    // Pire cas classique : 12 kHz décalé de 45°, dont aucun échantillon ne montre la vraie crête.
    Buffer l(12000);
    for (size_t i = 0; i < l.size(); ++i) l[i] = static_cast<float>(std::sin(2 * pi * 0.25 * static_cast<double>(i) + pi / 4));
    auto r = l;
    Limiter limiter;
    limiter.prepare(48000);
    for (size_t i = 0; i < l.size(); ++i) limiter.process(l[i], r[i], toGain(-2));
    SHOW(truePeakDb(l, 6000));
    CHECK(truePeakDb(l, 6000) < -1.9f);
    // Bruit à fond jusqu'à 18 kHz, comme un morceau très chargé. (Du bruit blanc jusqu'à 24 kHz dépasse de 0,7 dB.)
    auto n = noise(48000, 0.5f, 0.4);
    const auto stages = EqStages::make({true, FilterType::HighCut, 17000, 0, 0.7071f, 2}, 48000, 0);
    std::array<Biquad, 4> cut;
    for (size_t k = 0; k < 4; ++k) cut[k].set(stages.coefs[k]);
    for (auto& x : n)
        for (auto& f : cut) x = f.process(0, x);
    auto m = n;
    limiter.reset();
    for (size_t i = 0; i < n.size(); ++i) limiter.process(n[i], m[i], toGain(-2));
    SHOW(truePeakDb(n, 2000));
    CHECK(truePeakDb(n, 2000) < -1.8f);
}

static void equalizerMatchesAnalog() {
    double worst = 0, worstOld = 0;
    for (auto type : {FilterType::Bell, FilterType::HighShelf, FilterType::LowShelf})
        for (double f0 : {100.0, 1000.0, 5000.0, 10000.0, 15000.0})
            for (double gain : {-12.0, 6.0, 12.0})
                for (double q : {0.71, 2.0}) {
                    if (type != FilterType::Bell && q > 1) continue;
                    for (double f = 30; f < 20000; f *= 1.1) {
                        const double analog = 20 * std::log10(analogMagnitude(type, f / f0, q, gain));
                        worst = std::max(worst, std::abs(20 * std::log10(matched(type, 48000, f0, q, gain).magnitude(48000, f)) - analog));
                        worstOld = std::max(worstOld, std::abs(20 * std::log10(Coefs::make(type, 48000, f0, q, gain).magnitude(48000, f)) - analog));
                    }
                }
    SHOW(worst);
    SHOW(worstOld);
    CHECK(worst < 1.0);
}

static void equalizerSlopesAndSides() {
    for (int slope = 0; slope < 3; ++slope) {
        EqParams p;
        p.bands[0] = {true, FilterType::LowCut, 400, 0, 0.7071f, slope};
        const double octave = Equalizer::responseDb(p, 48000, 100) - Equalizer::responseDb(p, 48000, 50);
        CHECK(std::abs(octave - (slope == 0 ? 12 : slope == 1 ? 24 : 48)) < 0.5);
        CHECK(std::abs(Equalizer::responseDb(p, 48000, 400) + 3.0) < 0.1);
    }
    // Couper les côtés ne touche pas la voix, au milieu.
    Equalizer eq;
    eq.prepare(48000);
    EqParams p;
    p.bands[0] = {true, FilterType::Bell, 1000, -18, 0.7f, 0, EqChannel::Side};
    auto l = sine(48000, 1000, 0.1f, 0.5), r = l;
    const auto before = l;
    eq.process(l.data(), r.data(), static_cast<int>(l.size()), p);
    CHECK(std::abs(rmsDb(l, 12000) - rmsDb(before, 12000)) < 0.01f);
    l = before;
    for (size_t i = 0; i < l.size(); ++i) r[i] = -l[i];
    eq.process(l.data(), r.data(), static_cast<int>(l.size()), p);
    CHECK(std::abs(rmsDb(l, 12000) - rmsDb(before, 12000) + 18) < 0.2f);
}

static void equalizerDynamicBands() {
    float change[2];
    for (int k = 0; k < 2; ++k) {
        Equalizer eq;
        eq.prepare(48000);
        EqParams p;
        p.bands[0] = {true, FilterType::Bell, 3000, 0, 1.0f, 0, EqChannel::Stereo, -10, -30};
        auto l = sine(48000, 3000, toGain(k == 0 ? -40.0f : -10.0f), 1.0), r = l;
        const float before = rmsDb(l, 24000);
        inBlocks(l.size(), [&](size_t pos, int n) { eq.process(&l[pos], &r[pos], n, p); });
        change[k] = rmsDb(l, 24000) - before;
    }
    SHOW(change[0]);
    SHOW(change[1]);
    CHECK(std::abs(change[0]) < 0.1f); // en dessous du seuil : rien
    CHECK(std::abs(change[1] + 10) < 0.5f);
}

static void saturationDoesNotAlias() {
    // 7 kHz saturé : l'harmonique 5 (35 kHz) se replierait à 13 kHz.
    float alias[2];
    for (int k = 0; k < 2; ++k) {
        Oversampler over;
        over.prepare();
        auto l = sine(48000, 7000, 0.9f, 1.0), r = l;
        const auto shape = [](float x) { return std::tanh(3.0f * x) / 3.0f; };
        for (size_t i = 0; i < l.size(); ++i) {
            if (k == 0) l[i] = shape(l[i]);
            else over.process(l[i], r[i], shape);
        }
        alias[k] = at(l, 13000, 24000) - at(l, 7000, 24000);
    }
    SHOW(alias[0]);
    SHOW(alias[1]);
    CHECK(alias[1] < -75.0f);
    Oversampler over; // sans saturation : transparent, au retard annoncé
    over.prepare();
    const auto in = sine(48000, 15000, 0.5f, 0.2);
    auto l = in, r = in;
    float error = 0;
    for (size_t i = 0; i < l.size(); ++i) {
        over.process(l[i], r[i], [](float x) { return x; });
        if (i > 1000) error = std::max(error, std::abs(l[i] - in[i - Oversampler::latency]));
    }
    SHOW(error);
    CHECK(error < 0.005f);
}

static void compressorStylesDiffer() {
    // Rafales : la première milliseconde de chaque style montre s'il laisse passer l'attaque.
    float first[4], settled[4];
    for (int style = 0; style < 4; ++style) {
        Compressor comp;
        comp.prepare(48000);
        comp.set(static_cast<CompStyle>(style), -30, 4, 6, 120);
        const auto s = sine(48000, 500, 0.3f, 1.0);
        for (size_t i = 0; i < s.size(); ++i) {
            const float reduction = comp.next(s[i], s[i]);
            if (i == 240) first[style] = reduction;
            settled[style] = reduction;
        }
        std::printf("  style %d : %.1f dB apres 5 ms, %.1f dB installe\n", style, static_cast<double>(first[style]), static_cast<double>(settled[style]));
        CHECK(settled[style] > 8 && settled[style] < 17);
    }
    CHECK(first[3] > first[0] && first[0] > first[2]);
}

static void karaokeRemovesTheCentre() {
    // Chant au centre (800 Hz), guitare à gauche (1500 Hz), basse au centre (70 Hz).
    const auto vocal = sine(48000, 800, 0.2f, 3.0), guitar = sine(48000, 1500, 0.1f, 3.0), bass = sine(48000, 70, 0.2f, 3.0);
    Buffer l(vocal.size()), r(vocal.size()), mono(vocal.size()), before(vocal.size());
    for (size_t i = 0; i < l.size(); ++i) {
        l[i] = vocal[i] + bass[i] + guitar[i];
        r[i] = vocal[i] + bass[i];
        before[i] = 0.5f * (l[i] + r[i]);
    }
    MusicChain chain;
    chain.prepare(48000);
    MusicParams p;
    p.enhanceOn = p.levelOn = p.duckOn = false;
    p.karaoke = 1;
    inBlocks(l.size(), [&](size_t pos, int n) { chain.process(&l[pos], &r[pos], n, p, -120.0f); });
    for (size_t i = 0; i < l.size(); ++i) mono[i] = 0.5f * (l[i] + r[i]); // comme Discord
    const auto change = [&](double f) { return at(mono, f, 72000) - at(before, f, 72000); };
    SHOW(change(800));
    SHOW(change(1500));
    SHOW(change(70));
    CHECK(change(800) < -30);
    CHECK(change(1500) > -3);
    CHECK(std::abs(change(70)) < 1);
}

// Un coup bref sur un son tenu : de combien il dépasse ce qui l'entoure, en dB.
static float hitOver(const Buffer& b, size_t hit) { return rmsDb(b, hit, hit + 480) - rmsDb(b, hit - 9600, hit - 960); }

static void impactSharpensAttacks() {
    const size_t hit = 96000;
    const auto beat = [&](double freq) {
        auto b = sine(48000, freq, 0.05f, 3.0);
        for (size_t i = 0; i < 3000; ++i) b[hit + i] *= 1.0f + 2.5f * static_cast<float>(std::exp(-static_cast<double>(i) / 900.0));
        return b;
    };
    for (double freq : {90.0, 2500.0}) {
        float over[2], sustained[2];
        for (int k = 0; k < 2; ++k) {
            MultibandDensity density;
            density.prepare(48000, musicTuning);
            auto l = beat(freq), r = l;
            for (size_t i = 0; i < l.size(); ++i) density.process(l[i], r[i], 0.4f, {}, k == 0 ? 0.0f : 1.0f);
            over[k] = hitOver(l, hit);
            sustained[k] = rmsDb(l, 72000, 90000);
        }
        SHOW(over[1] - over[0]);
        SHOW(sustained[1] - sustained[0]);
        CHECK(over[1] - over[0] > 2.5f);
        CHECK(std::abs(sustained[1] - sustained[0]) < 0.3f); // un son tenu n'est pas touché
    }
}

static void subOctaveGoesDown() {
    SubOctave sub;
    sub.prepare(48000);
    auto b = sine(48000, 80, 0.3f, 2.0);
    for (auto& x : b) x = sub.next(x);
    SHOW(at(b, 40, 48000));
    SHOW(at(b, 80, 48000));
    CHECK(at(b, 40, 48000) > -20.0f);
    CHECK(at(b, 40, 48000) > at(b, 80, 48000) + 10.0f);
    auto high = sine(48000, 400, 0.3f, 1.0); // rien à diviser : rien ne sort
    sub.reset();
    for (auto& x : high) x = sub.next(x);
    CHECK(rmsDb(high, 24000) < -45.0f);
}

static void popFilterCatchesPlosives() {
    auto voice = fakeVoice(48000, 3.0);
    auto popped = voice;
    for (double at : {1.0, 1.9})
        for (int i = 0; i < 4800; ++i) popped[static_cast<size_t>(at * 48000) + static_cast<size_t>(i)] += 0.7f * static_cast<float>(std::sin(2 * pi * 55 * i / 48000.0) * std::exp(-i / 1500.0));
    const auto pass = [](Buffer x) {
        PopFilter filter;
        filter.prepare(48000);
        auto r = x;
        for (size_t i = 0; i < x.size(); ++i) filter.process(x[i], r[i], 1.0f);
        return x;
    };
    const auto clean = pass(voice), fixed = pass(popped);
    float before = 0, after = 0;
    for (size_t i = 48000; i < 48000 + 4800; ++i) before = std::max(before, std::abs(popped[i] - voice[i])), after = std::max(after, std::abs(fixed[i] - clean[i]));
    SHOW(toDb(after) - toDb(before));
    SHOW(rmsDb(clean, 48000) - rmsDb(voice, 48000));
    CHECK(toDb(after) - toDb(before) < -5.0f);
    CHECK(rmsDb(fixed, 48000 + 1000, 48000 + 4800) < rmsDb(popped, 48000 + 1000, 48000 + 4800) - 5.0f);
    CHECK(std::abs(rmsDb(clean, 48000) - rmsDb(voice, 48000)) < 0.3f);
}

int main() {
    const std::pair<const char*, void (*)()> tests[] = {
        {"limiteur", limiterNeverExceedsCeiling},
        {"reduction de bruit", noiseReducerLatencyAndReduction},
        {"voix : transparence", voiceChainIsTransparentWhenOff},
        {"voix : choix de l'entree", voiceInputModes},
        {"porte", gateClosesAndOpens},
        {"compresseur", compressorEvensLevels},
        {"de-esseur", deEsserHitsOnlySibilance},
        {"bascule de la reduction de bruit", denoiseToggleDoesNotClick},
        {"baisse de la musique", duckingFollowsVoice},
        {"volume egalise", levelerBringsTracksTogether},
        {"egaliseur", equalizerMatchesItsCurve},
        {"densite : bandes recollees", densityRebuildsTheSignal},
        {"musique : basses et clarte", musicBassAndClarity},
        {"volume egalise : silences", levelerHoldsDuringPauses},
        {"voix radio", radioVoiceIsDenseAndSteady},
        {"limiteur : vraies cretes", limiterHoldsTruePeaks},
        {"egaliseur : fidele a l'analogique", equalizerMatchesAnalog},
        {"egaliseur : pentes et cotes", equalizerSlopesAndSides},
        {"egaliseur : bandes dynamiques", equalizerDynamicBands},
        {"saturation sans repliement", saturationDoesNotAlias},
        {"compresseur : styles", compressorStylesDiffer},
        {"karaoke", karaokeRemovesTheCentre},
        {"impact", impactSharpensAttacks},
        {"sub", subOctaveGoesDown},
        {"anti-pop", popFilterCatchesPlosives},
        {"lien voix", voiceLinkCarriesLevel},
    };
    for (const auto& [name, run] : tests) {
        std::printf("%s\n", name);
        run();
    }
    std::printf(failures == 0 ? "Tout passe.\n" : "%d echec(s).\n", failures);
    return failures == 0 ? 0 : 1;
}
