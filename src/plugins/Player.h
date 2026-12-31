// Lecteur de fichiers : liste de lecture côté interface, son préparé à l'avance côté audio.
#pragma once

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace reka {

class Player : private juce::Timer {
public:
    enum class Loop { None, All, One };

    Player();
    ~Player() override;

    // --- Thread de l'interface ---
    void add(const juce::StringArray& paths); // fichiers ou dossiers
    void remove(int row);
    void clear();
    void play(int row);
    void setPlaying(bool);
    void next(int step); // +1 ou -1
    void seek(double seconds);
    bool isPlaying() const { return playing_.load(); }
    int current() const { return current_; }
    double position() const { return position_.load(); }
    double length() const { return length_.load(); }
    const juce::StringArray& files() const { return files_; }
    juce::String wildcard() const { return formats_.getWildcardForAllFormats(); }
    // Réglages du plugin, lus à chaque changement de morceau.
    std::function<Loop()> loop = [] { return Loop::All; };
    std::function<bool()> shuffle = [] { return false; };
    std::function<double()> crossfade = [] { return 0.0; };  // secondes
    std::function<bool()> evenVolume = [] { return true; };  // même volume pour tous, mesuré avant de jouer

    // Tout thread : la liste sera chargée par l'interface, en pause (jamais de son par surprise dans le micro).
    void restore(const juce::StringArray& files, int current);
    juce::StringArray snapshot(int& current) const;

    // --- Thread audio ---
    void prepare(double sampleRate, int maxBlock);
    void render(juce::AudioBuffer<float>&, int count); // écrit du silence en pause

private:
    struct Track;
    void timerCallback() override;
    void load(int row, bool start, double fadeSeconds = 0.3);
    bool mix(Track&, juce::AudioBuffer<float>&, int count, float target, float step); // faux : disque en retard
    void publish(); // copie de la liste pour snapshot()

    juce::AudioFormatManager formats_;
    juce::TimeSliceThread reader_{"REKA Deck"};
    juce::StringArray files_;
    int current_ = -1;
    juce::Random random_;

    juce::SpinLock trackLock_; // tenu un instant pour échanger le morceau ; l'audio n'attend jamais
    std::unique_ptr<Track> track_, leaving_; // leaving_ : le morceau qui s'efface pendant un enchaînement
    juce::AudioBuffer<float> scratch_;
    std::atomic<bool> playing_{false}, finished_{false};
    std::atomic<double> position_{0}, length_{0};
    double rate_ = 48000.0;
    int maxBlock_ = 512;

    juce::CriticalSection listLock_;
    juce::StringArray saved_, pending_;
    int savedCurrent_ = -1, pendingCurrent_ = -1;
    bool hasPending_ = false;
};

} // namespace reka
