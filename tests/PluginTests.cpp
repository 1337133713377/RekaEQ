// Les plugins comme un hôte les voit : son, sauvegarde, lecteur, et une capture de chaque fenêtre.
#include "plugins/Eq.h"
#include "plugins/Music.h"
#include "plugins/Voice.h"

#include <juce_events/juce_events.h>

#include <cstdio>
#include <cstdlib>
#include <new>
#include <thread>

using namespace juce;

// Toute réservation de mémoire faite pendant processBlock est comptée : elle peut faire craquer le son.
static thread_local bool inAudio = false;
static std::atomic<int> audioAllocations{0};
void* operator new(std::size_t size) {
    if (inAudio) ++audioAllocations;
    if (void* memory = std::malloc(size)) return memory;
    throw std::bad_alloc();
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }

static int failures = 0;
#define CHECK(condition)                                                        \
    do {                                                                        \
        if (!(condition)) {                                                     \
            ++failures;                                                         \
            std::printf("  ECHEC ligne %d : %s\n", __LINE__, #condition);       \
        }                                                                       \
    } while (false)

static constexpr double rate = 48000.0;
static constexpr int block = 480;

static void pump(int ms) {
#if JUCE_LINUX || JUCE_WINDOWS
    const auto end = Time::getMillisecondCounter() + static_cast<uint32>(ms);
    while (Time::getMillisecondCounter() < end) {
        Timer::callPendingTimersSynchronously();
        Thread::sleep(5);
    }
#endif
}

static void set(reka::RekaProcessor& p, const String& id, float v) {
    auto* parameter = p.apvts.getParameter(id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(v));
}

// Fait passer un sinus et renvoie le niveau de sortie sur la fin, en dB.
static float run(reka::RekaProcessor& p, double seconds, float level, double freq = 440.0) {
    MidiBuffer midi;
    AudioBuffer<float> buffer(2, block);
    double sum = 0;
    int counted = 0;
    const int blocks = static_cast<int>(seconds * rate / block);
    static int64 phase = 0;
    for (int b = 0; b < blocks; ++b) {
        for (int i = 0; i < block; ++i, ++phase) {
            const float x = level * static_cast<float>(std::sin(MathConstants<double>::twoPi * freq * static_cast<double>(phase) / rate));
            buffer.setSample(0, i, x);
            buffer.setSample(1, i, x);
        }
        p.processBlock(buffer, midi);
        if (b >= blocks * 3 / 4) {
            for (int i = 0; i < block; ++i) sum += static_cast<double>(buffer.getSample(0, i)) * static_cast<double>(buffer.getSample(0, i));
            counted += block;
        }
    }
    return static_cast<float>(10.0 * std::log10(sum / std::max(1, counted) + 1e-20));
}

template <typename P>
static void common(const char* name) {
    std::printf("%s : hote\n", name);
    P p;
    p.prepareToPlay(rate, block);
    // NaN et infini en entrée : la sortie reste saine, et le plugin s'en remet.
    AudioBuffer<float> bad(2, block);
    MidiBuffer midi;
    for (int i = 0; i < block; ++i) {
        bad.setSample(0, i, std::numeric_limits<float>::quiet_NaN());
        bad.setSample(1, i, std::numeric_limits<float>::infinity());
    }
    p.processBlock(bad, midi);
    for (int i = 0; i < block; ++i) CHECK(std::isfinite(bad.getSample(0, i)));
    CHECK(std::isfinite(run(p, 0.5, 0.1f)));

    // Contourné : le son d'origine, au même niveau.
    set(p, "bypass", 1);
    CHECK(std::abs(run(p, 1.0, 0.1f) - (-23.01f)) < 0.05f);
    set(p, "bypass", 0);

    // Bloc plus grand qu'annoncé.
    AudioBuffer<float> big(2, block * 5 + 7);
    big.clear();
    p.processBlock(big, midi);

    // Chaque réglage prêt garde un son sain, et la sauvegarde rend exactement la même chose.
    for (int i = 0; i < static_cast<int>(p.presets().size()); ++i) {
        p.applyPreset(i);
        for (const auto& [id, v] : p.presets()[static_cast<size_t>(i)].values) {
            CHECK(p.apvts.getParameter(id) != nullptr);
            if (std::abs(p.value(id) - v) >= 0.02f * std::max(1.0f, std::abs(v))) std::printf("  %s : %f au lieu de %f\n", id, static_cast<double>(p.value(id)), static_cast<double>(v));
            CHECK(std::abs(p.value(id) - v) < 0.02f * std::max(1.0f, std::abs(v)));
        }
        CHECK(std::isfinite(run(p, 0.2, 0.2f)));
    }
    // Réglages de l'utilisateur, avec un nom difficile.
    const String mine = String::fromUTF8("Ma voix / été : n°1");
    set(p, "output", -5);
    CHECK(p.saveUserPreset(mine));
    CHECK(p.userPresets().size() == 1);
    set(p, "output", 3);
    CHECK(p.loadUserPreset(p.userPresets()[0]));
    CHECK(std::abs(p.value("output") + 5) < 0.05f);
    CHECK(!p.saveUserPreset("  "));
    CHECK(!p.loadUserPreset("absent"));

    // Annuler, rétablir.
    p.markUndo();
    set(p, "output", 6);
    p.markUndo();
    CHECK(p.undo.undo());
    CHECK(std::abs(p.value("output") + 5) < 0.05f);
    CHECK(p.undo.redo());
    CHECK(std::abs(p.value("output") - 6) < 0.05f);

    // A/B : B part de A, puis chacun garde ses réglages.
    const float atA = p.value("output");
    p.swapAB();
    CHECK(std::abs(p.value("output") - atA) < 0.01f);
    set(p, "output", -7);
    p.swapAB();
    CHECK(std::abs(p.value("output") - atA) < 0.01f);
    p.swapAB();
    CHECK(std::abs(p.value("output") + 7) < 0.01f);
    MemoryBlock state;
    p.getStateInformation(state);
    P copy;
    copy.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    for (int i = 0; i < p.getParameters().size(); ++i) CHECK(std::abs(p.getParameters()[i]->getValue() - copy.getParameters()[i]->getValue()) < 1e-5f);
    CHECK(copy.presetName() == p.presetName());
    copy.setStateInformation("n'importe quoi", 14); // un état abîmé ne fait rien
}

static void duckingAcrossPlugins() {
    std::printf("REKA Voice baisse REKA Music\n");
    reka::VoiceProcessor voice;
    reka::MusicProcessor music;
    for (auto* p : {static_cast<reka::RekaProcessor*>(&voice), static_cast<reka::RekaProcessor*>(&music)}) p->prepareToPlay(rate, block);
    set(voice, "link", 2);
    set(music, "link", 2);
    set(voice, "denoise_on", 0);
    set(music, "level_on", 0);
    set(music, "enhance_on", 0);
    set(music, "duck", 15);
    set(music, "carve", 0);
    const auto both = [&](double seconds, float voiceLevel) {
        float level = 0;
        for (int i = 0; i < static_cast<int>(seconds * 10); ++i) {
            run(voice, 0.1, voiceLevel);
            level = run(music, 0.1, 0.1f);
        }
        return level;
    };
    const float before = both(1.0, 0.0f), during = both(1.0, 0.2f), after = both(4.0, 0.0f);
    std::printf("  avant %.1f, pendant %.1f, apres %.1f dB\n", static_cast<double>(before), static_cast<double>(during), static_cast<double>(after));
    CHECK(std::abs(before - during - 15.0f) < 0.5f);
    CHECK(std::abs(before - after) < 0.5f);
}

static void calibrationListens() {
    std::printf("Regler sur ma voix\n");
    reka::VoiceProcessor voice;
    voice.setRateAndBufferSizeDetails(rate, block);
    voice.prepareToPlay(rate, block);
    // Micro branché à droite seulement : 130 Hz riche en harmoniques, coupé de pauses, sur un léger souffle.
    voice.startCalibration();
    Random random(3);
    MidiBuffer midi;
    AudioBuffer<float> buffer(2, block);
    int64 t = 0;
    while (voice.calibrationProgress() < 1.0f && t < 48000 * 20) {
        for (int i = 0; i < block; ++i, ++t) {
            const double s = static_cast<double>(t) / rate, on = std::fmod(s, 1.5) < 1.0 ? 1.0 : 0.0;
            double x = 0;
            for (int h = 1; h < 40; ++h) x += std::sin(MathConstants<double>::twoPi * 130.0 * h * s) / (h * std::sqrt(h));
            buffer.setSample(0, i, 0.0f);
            buffer.setSample(1, i, static_cast<float>(0.03 * on * x) + 0.0003f * (random.nextFloat() * 2 - 1));
        }
        voice.processBlock(buffer, midi);
    }
    const auto c = voice.finishCalibration();
    std::printf("  voix %.1f, bruit %.1f, hauteur %.0f Hz, porte %.0f, gain %.1f\n", static_cast<double>(c.speechDb), static_cast<double>(c.noiseDb), static_cast<double>(c.pitchHz), static_cast<double>(c.gateDb), static_cast<double>(c.inputGainDb));
    CHECK(c.problem == reka::dsp::Calibration::Problem::None);
    CHECK(c.input == 2);
    CHECK(voice.value("mode") > 1.5f && voice.value("mode") < 2.5f);
    CHECK(std::abs(c.pitchHz - 130.0f) < 4.0f);
    CHECK(c.gateDb < c.speechDb + c.inputGainDb - 15.0f && c.gateDb > c.noiseDb + c.inputGainDb + 5.0f);
    CHECK(!voice.isCalibrating());

    // Silence : rien n'est changé.
    const float gate = voice.value("gate");
    voice.startCalibration();
    while (voice.calibrationProgress() < 1.0f) {
        buffer.clear(); // à chaque bloc : le plugin y écrit sa sortie, qui repartirait en larsen
        voice.processBlock(buffer, midi);
    }
    CHECK(voice.finishCalibration().problem != reka::dsp::Calibration::Problem::None);
    CHECK(voice.value("gate") == gate);
}

// Un vrai thread audio joue pendant que l'interface change tout, comme chez l'hôte.
template <typename P>
static void stress(const char* name, const std::function<void(P&, Random&)>& extra) {
    std::printf("%s : interface et audio en meme temps\n", name);
    P p;
    p.setRateAndBufferSizeDetails(rate, block);
    p.prepareToPlay(rate, block);
    std::atomic<bool> stop{false}, healthy{true};
    std::thread audio([&] {
        AudioBuffer<float> buffer(2, block);
        MidiBuffer midi;
        Random random(5);
        while (!stop) {
            for (int i = 0; i < block; ++i) buffer.setSample(0, i, 0.2f * (random.nextFloat() * 2 - 1)), buffer.setSample(1, i, buffer.getSample(0, i));
            inAudio = true;
            p.processBlock(buffer, midi);
            inAudio = false;
            for (int i = 0; i < block; ++i)
                if (!std::isfinite(buffer.getSample(0, i)) || std::abs(buffer.getSample(0, i)) > 16.0f) healthy = false;
            Thread::sleep(1);
        }
    });
    Random random(9);
    std::unique_ptr<AudioProcessorEditor> editor;
    MemoryBlock state;
    for (int i = 0; i < 160; ++i) {
        auto* parameter = p.getParameters()[random.nextInt(p.getParameters().size())];
        parameter->setValueNotifyingHost(random.nextFloat());
        if (i % 9 == 0) p.applyPreset(random.nextInt(static_cast<int>(p.presets().size())));
        if (i % 13 == 0) p.getStateInformation(state);
        if (i % 26 == 14) p.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
        if (i % 17 == 0) p.swapAB();
        if (i % 40 == 5) editor.reset(p.createEditor());
        if (i % 40 == 35) editor.reset();
        extra(p, random);
        pump(4);
    }
    editor.reset();
    stop = true;
    audio.join();
    CHECK(healthy.load());
    std::printf("  %d reservation(s) de memoire sur le thread audio\n", audioAllocations.load());
    CHECK(audioAllocations.exchange(0) == 0);
}

template <typename P>
static void capture(const File& folder, const char* name, const std::function<void(P&)>& setup, const std::function<void(P&, int)>& step) {
    P p;
    p.setRateAndBufferSizeDetails(rate, block);
    p.prepareToPlay(rate, block);
    setup(p);
    const std::unique_ptr<AudioProcessorEditor> editor(p.createEditorAndMakeActive());
    editor->addToDesktop(0);
    editor->setVisible(true);
    for (int i = 0; i < 230; ++i) {
        for (int k = 0; k < 3; ++k) step(p, i);
        pump(34);
    }
    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 2.0f);
    const auto file = folder.getChildFile(String(name) + ".png");
    file.deleteFile();
    FileOutputStream stream(file);
    CHECK(PNGImageFormat().writeImageToStream(image, stream));
}

int main(int argc, char** argv) {
    const ScopedJuceInitialiser_GUI gui;
    const File folder = File::getCurrentWorkingDirectory().getChildFile(argc > 1 ? argv[1] : "captures");
    folder.createDirectory();

    const auto presets = folder.getChildFile("reglages-test");
    presets.deleteRecursively();
    reka::RekaProcessor::setPresetRoot(presets);
    common<reka::VoiceProcessor>("REKA Voice");
    common<reka::EqProcessor>("REKA EQ");
    common<reka::MusicProcessor>("REKA Music");
    duckingAcrossPlugins();
    calibrationListens();
    stress<reka::VoiceProcessor>("REKA Voice", [](auto& p, Random& random) {
        if (random.nextInt(12) == 0) p.startCalibration();
        if (random.nextInt(12) == 0) p.cancelCalibration();
    });
    stress<reka::EqProcessor>("REKA EQ", [](auto&, Random&) {});
    stress<reka::MusicProcessor>("REKA Music", [](auto&, Random&) {});
    presets.deleteRecursively();

    if (argc > 2) {
        std::printf(failures == 0 ? "Tout passe.\n" : "%d echec(s).\n", failures);
        return failures == 0 ? 0 : 1;
    }
    std::printf("Captures\n");
    Random random(1);
    const auto feed = [&](reka::RekaProcessor& p, float level) {
        AudioBuffer<float> buffer(2, block);
        MidiBuffer midi;
        static float low = 0;
        for (int i = 0; i < block; ++i) {
            low = 0.95f * low + 0.3f * level * (random.nextFloat() * 2 - 1);
            buffer.setSample(0, i, low);
            buffer.setSample(1, i, low * 0.9f);
        }
        p.processBlock(buffer, midi);
    };
    const auto talking = [](int i) { return (i / 45) % 2 == 1; };
    capture<reka::VoiceProcessor>(folder, "reka-voice", [](auto& p) { p.applyPreset(0); set(p, "denoise", 0); set(p, "gate_mode", 1); },
                                  [&](auto& p, int) { feed(p, 0.5f); });
    int64 spoken = 0;
    capture<reka::VoiceProcessor>(folder, "reka-voice-reglage", [](auto&) {}, [&](auto& p, int i) {
        if (i == 3)
            for (auto* child : p.getActiveEditor()->getChildComponent(0)->getChildren())
                if (auto* button = dynamic_cast<TextButton*>(child); button != nullptr && button->getButtonText().contains("ma voix") && !p.isCalibrating()) button->onClick();
        AudioBuffer<float> buffer(2, block);
        MidiBuffer midi;
        for (int k = 0; k < 2; ++k) { // assez vite pour finir avant la capture
            for (int n = 0; n < block; ++n, ++spoken) {
                const double s = static_cast<double>(spoken) / rate;
                double x = 0;
                for (int h = 1; h < 40; ++h) x += std::sin(MathConstants<double>::twoPi * 118.0 * h * s) / (h * std::sqrt(h));
                buffer.setSample(0, n, static_cast<float>(std::fmod(s, 1.5) < 1.0 ? 0.05 * x : 0.0) + 0.0005f * (random.nextFloat() * 2 - 1));
                buffer.setSample(1, n, buffer.getSample(0, n));
            }
            p.processBlock(buffer, midi);
        }
    });
    capture<reka::EqProcessor>(folder, "reka-eq", [](auto& p) { p.applyPreset(2); }, [&](auto& p, int) { feed(p, 0.5f); });
    reka::VoiceLink link;
    capture<reka::MusicProcessor>(folder, "reka-music", [](auto& p) { p.applyPreset(1); },
                                  [&](auto& p, int i) {
                                      link.publish(0, talking(i) ? -22.0f + 6.0f * random.nextFloat() : -90.0f);
                                      feed(p, 0.5f);
                                  });
    std::printf(failures == 0 ? "Tout passe.\n" : "%d echec(s).\n", failures);
    return failures == 0 ? 0 : 1;
}
