// Base des quatre plugins : réglages, sauvegarde, contournement, retard annoncé et niveaux.
#pragma once

#include "dsp/Core.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace reka {

struct Preset {
    juce::String name;
    std::vector<std::pair<const char*, float>> values; // le reste revient au réglage de départ
};

using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

// `middle` : valeur placée au centre du bouton (0 : échelle régulière).
void addFloat(Layout&, const char* id, const char* name, float min, float max, float def, const char* unit, int decimals = 1, float middle = 0);
void addBool(Layout&, const char* id, const char* name, bool def);
void addChoice(Layout&, const char* id, const char* name, const juce::StringArray& choices, int def);
void addLink(Layout&); // choix du lien voix, identique dans tous les plugins

class RekaProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    RekaProcessor(const juce::String& name, Layout layout, std::vector<Preset> presets);
    ~RekaProcessor() override;

    juce::UndoManager undo{30000, 30}; // avant apvts, qui s'en sert
    juce::AudioProcessorValueTreeState apvts;

    const std::vector<Preset>& presets() const { return presets_; }
    void applyPreset(int index);
    // Fin d'un geste : ce qui suit s'annulera à part. JUCE note les valeurs avec du retard, copyState l'oblige à le faire.
    void markUndo() {
        apvts.copyState();
        undo.beginNewTransaction();
    }

    // Réglages enregistrés par l'utilisateur : un fichier par nom, dans le dossier REKA de l'ordinateur.
    juce::StringArray userPresets() const;
    bool saveUserPreset(const juce::String& name);
    bool loadUserPreset(const juce::String& name);
    void deleteUserPreset(const juce::String& name);
    static void setPresetRoot(const juce::File&); // pour les tests

    juce::String presetName() const { return apvts.state.getProperty("preset", "").toString(); }

    // Deux versions des réglages, pour comparer d'un clic.
    void swapAB();
    bool showingB() const { return showingB_; }

    // Crêtes depuis la dernière lecture, pour les VU-mètres.
    std::array<std::atomic<float>, 2> inputPeak{}, outputPeak{};

    float value(const char* id) const { return apvts.getRawParameterValue(id)->load(std::memory_order_relaxed); }
    bool isOn(const char* id) const { return value(id) > 0.5f; }

    // --- juce::AudioProcessor ---
    const juce::String getName() const override { return name_; }
    void prepareToPlay(double sampleRate, int blockSize) final;
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) final;
    using juce::AudioProcessor::processBlock;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypass_; }
    bool hasEditor() const override { return true; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

protected:
    virtual void prepareDsp(double sampleRate, int maxBlock) = 0;
    // Toujours deux canaux et `count` <= maxBlock. L'entrée ne contient ni NaN ni infini.
    virtual void processDsp(float* left, float* right, int count) = 0;
    virtual int dspLatency() const = 0;
    virtual void saveExtra(juce::ValueTree&) {}
    virtual void loadExtra(const juce::ValueTree&) {}

private:
    void timerCallback() override;
    static bool isWiring(const juce::String& id); // branchement, pas son : jamais dans un réglage
    juce::File presetFile(const juce::String& name) const;
    void setParameter(juce::RangedAudioParameter&, float normalised);

    juce::String name_;
    juce::ValueTree other_;
    bool showingB_ = false;
    std::vector<Preset> presets_;
    juce::AudioProcessorParameter* bypass_ = nullptr;
    juce::AudioBuffer<float> work_, dry_;
    dsp::Delay dryDelay_;
    dsp::Smooth bypassMix_;
    int maxBlock_ = 0, maxDelay_ = 0;
};

} // namespace reka
