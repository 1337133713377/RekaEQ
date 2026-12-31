// Jingles : six sons courts gardés en mémoire, lancés d'un clic par-dessus la musique.
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

namespace reka {

class Jingles : private juce::Timer {
public:
    static constexpr int count = 6;
    static constexpr double maxSeconds = 60.0;

    Jingles();
    ~Jingles() override { stopTimer(); }

    // --- Thread de l'interface ---
    bool load(int pad, const juce::File&); // faux : fichier illisible
    void clear(int pad);
    void trigger(int pad);                 // lance, ou arrête s'il joue déjà
    juce::String file(int pad) const;
    float progress(int pad) const;         // 0 : à l'arrêt

    // Tout thread : chargé ensuite par l'interface.
    void restore(const juce::StringArray& files);
    juce::StringArray snapshot() const;

    // --- Thread audio ---
    void prepare(double sampleRate) { rate_ = sampleRate; }
    void render(float* left, float* right, int count); // ajoute au contenu

private:
    struct Clip {
        juce::AudioBuffer<float> audio;
        double rate = 0;
    };
    struct Pad {
        std::unique_ptr<Clip> clip;
        std::atomic<int> position{-1};
        std::atomic<bool> stop{false};
        float gain = 0;
    };
    void timerCallback() override;
    std::unique_ptr<Clip> read(const juce::File&) const;

    juce::AudioFormatManager formats_;
    std::array<Pad, count> pads_;
    juce::SpinLock lock_;
    std::atomic<double> rate_{48000.0};
    juce::CriticalSection namesLock_;
    juce::StringArray names_;
    bool pending_ = false;
};

} // namespace reka
