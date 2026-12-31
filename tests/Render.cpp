// Passe un fichier audio dans un plugin, comme un hôte : pour écouter ou mesurer un réglage sans ouvrir REKA.
//   reka_render voice entrée.wav sortie.wav "Radio FM" [réglage=valeur …]
#include "plugins/Eq.h"
#include "plugins/Music.h"
#include "plugins/Voice.h"

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <cstdio>

using namespace juce;

int main(int argc, char** argv) {
    const ScopedJuceInitialiser_GUI gui;
    if (argc < 5) {
        std::printf("reka_render voice|eq|music entree sortie.wav \"reglage pret\" [id=valeur ...]\n");
        return 1;
    }
    std::unique_ptr<reka::RekaProcessor> plugin;
    const String kind(argv[1]);
    if (kind == "voice") plugin = std::make_unique<reka::VoiceProcessor>();
    else if (kind == "eq") plugin = std::make_unique<reka::EqProcessor>();
    else plugin = std::make_unique<reka::MusicProcessor>();

    AudioFormatManager formats;
    formats.registerBasicFormats();
    const auto folder = File::getCurrentWorkingDirectory();
    const std::unique_ptr<AudioFormatReader> reader(formats.createReaderFor(folder.getChildFile(String::fromUTF8(argv[2]))));
    if (reader == nullptr) return 2;
    const String wanted = String::fromUTF8(argv[4]);
    bool found = wanted.isEmpty();
    for (size_t i = 0; i < plugin->presets().size(); ++i)
        if (plugin->presets()[i].name == wanted) {
            plugin->applyPreset(static_cast<int>(i));
            found = true;
        }
    if (!found) return 3;
    for (int i = 5; i < argc; ++i) {
        const String pair(argv[i]);
        if (pair == "auto=1") continue; // réglage automatique sur la voix, toujours en dernier
        auto* p = plugin->apvts.getParameter(pair.upToFirstOccurrenceOf("=", false, false));
        if (p == nullptr) return 4;
        p->setValueNotifyingHost(p->convertTo0to1(pair.fromFirstOccurrenceOf("=", false, false).getFloatValue()));
    }

    constexpr int block = 480;
    plugin->setRateAndBufferSizeDetails(reader->sampleRate, block);
    plugin->prepareToPlay(reader->sampleRate, block);
    const int latency = plugin->getLatencySamples(), length = static_cast<int>(reader->lengthInSamples);
    AudioBuffer<float> audio(2, length + latency + block);
    audio.clear();
    reader->read(&audio, 0, length, 0, true, true);
    if (reader->numChannels == 1) audio.copyFrom(1, 0, audio, 0, 0, length);
    MidiBuffer midi;
    if (auto* voice = dynamic_cast<reka::VoiceProcessor*>(plugin.get()); voice != nullptr && String(argv[argc - 1]) == "auto=1") {
        voice->startCalibration();
        for (int at = 0; voice->calibrationProgress() < 1.0f; at = (at + block) % std::max(block, length - block)) {
            AudioBuffer<float> part(2, block);
            for (int ch = 0; ch < 2; ++ch) part.copyFrom(ch, 0, audio, ch, at, block);
            voice->processBlock(part, midi);
        }
        const auto c = voice->finishCalibration();
        std::printf("probleme %d voix %.1f bruit %.1f hauteur %.0f | gain %.1f porte %.0f bruit %.0f%% coupe-bas %.0f grave %.1f presence %.1f air %.1f deess %.0f%% %.0f Hz\n", static_cast<int>(c.problem), static_cast<double>(c.speechDb),
                    static_cast<double>(c.noiseDb), static_cast<double>(c.pitchHz), static_cast<double>(c.inputGainDb), static_cast<double>(c.gateDb), static_cast<double>(c.denoise), static_cast<double>(c.lowCutHz),
                    static_cast<double>(c.lowDb), static_cast<double>(c.presenceDb), static_cast<double>(c.airDb), static_cast<double>(c.deess), static_cast<double>(c.deessHz));
    }
    for (int at = 0; at + block <= audio.getNumSamples(); at += block) {
        AudioBuffer<float> part(audio.getArrayOfWritePointers(), 2, at, block);
        plugin->processBlock(part, midi);
    }
    const auto file = folder.getChildFile(String::fromUTF8(argv[3]));
    file.deleteFile();
    std::unique_ptr<OutputStream> stream = file.createOutputStream();
    if (stream == nullptr) return 5;
    WavAudioFormat wav;
    const auto writer = wav.createWriterFor(stream, AudioFormatWriterOptions{}.withSampleRate(reader->sampleRate).withNumChannels(2).withBitsPerSample(24));
    return writer != nullptr && writer->writeFromAudioSampleBuffer(audio, latency, length) ? 0 : 6;
}
