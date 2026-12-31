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
    CHECK(chain.latencyFor(p) < 100);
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
        {"lien voix", voiceLinkCarriesLevel},
    };
    for (const auto& [name, run] : tests) {
        std::printf("%s\n", name);
        run();
    }
    std::printf(failures == 0 ? "Tout passe.\n" : "%d echec(s).\n", failures);
    return failures == 0 ? 0 : 1;
}
