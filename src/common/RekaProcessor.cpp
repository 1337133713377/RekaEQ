#include "RekaProcessor.h"

namespace reka {

using namespace juce;

namespace {
constexpr int parameterVersion = 1;
}

void addFloat(Layout& layout, const char* id, const char* name, float min, float max, float def, const char* unit, int decimals, float middle) {
    NormalisableRange<float> range(min, max);
    if (middle != 0.0f) range.setSkewForCentre(middle);
    const String suffix = String::fromUTF8(unit);
    layout.add(std::make_unique<AudioParameterFloat>(
        ParameterID{id, parameterVersion}, String::fromUTF8(name), range, def,
        AudioParameterFloatAttributes()
            .withLabel(suffix)
            .withStringFromValueFunction([decimals](float v, int) {
                if (decimals == 0) return String(roundToInt(v)); // String(v, 0) garderait toutes les décimales
                const String text(v, decimals);
                return text.containsOnly("-0.") ? text.removeCharacters("-") : text;
            })
            .withValueFromStringFunction([](const String& text) { return text.replaceCharacter(',', '.').getFloatValue(); })));
}

void addBool(Layout& layout, const char* id, const char* name, bool def) {
    layout.add(std::make_unique<AudioParameterBool>(ParameterID{id, parameterVersion}, String::fromUTF8(name), def));
}

void addChoice(Layout& layout, const char* id, const char* name, const StringArray& choices, int def) {
    layout.add(std::make_unique<AudioParameterChoice>(ParameterID{id, parameterVersion}, String::fromUTF8(name), choices, def));
}

void addLink(Layout& layout) { addChoice(layout, "link", "Lien voix", {"Lien 1", "Lien 2", "Lien 3", "Lien 4"}, 0); }

static Layout withBypass(Layout layout) {
    layout.add(std::make_unique<AudioParameterBool>(ParameterID{"bypass", parameterVersion}, "Contournement", false));
    return layout;
}

RekaProcessor::RekaProcessor(const String& name, Layout layout, std::vector<Preset> presets)
    : AudioProcessor(BusesProperties().withInput("Entrée", AudioChannelSet::stereo()).withOutput("Sortie", AudioChannelSet::stereo())),
      apvts(*this, &undo, "REKA", withBypass(std::move(layout))), name_(name), presets_(std::move(presets)) {
    bypass_ = apvts.getParameter("bypass");
    startTimerHz(10);
}

RekaProcessor::~RekaProcessor() { stopTimer(); }

bool RekaProcessor::isWiring(const String& id) { return id == "bypass" || id == "link" || id == "mode"; }

void RekaProcessor::setParameter(RangedAudioParameter& parameter, float target) {
    if (std::abs(parameter.getValue() - target) <= 1.0e-6f) return;
    parameter.beginChangeGesture();
    parameter.setValueNotifyingHost(target);
    parameter.endChangeGesture();
}

static File& presetRoot() {
    static File root = File::getSpecialLocation(File::userApplicationDataDirectory).getChildFile("REKA").getChildFile("Plugins");
    return root;
}

void RekaProcessor::setPresetRoot(const File& root) { presetRoot() = root; }

File RekaProcessor::presetFile(const String& name) const {
    const auto clean = File::createLegalFileName(name.trim()).trimCharactersAtStart(".").substring(0, 80);
    return clean.isEmpty() ? File() : presetRoot().getChildFile(name_).getChildFile(clean + ".rekapreset");
}

StringArray RekaProcessor::userPresets() const {
    StringArray names;
    for (const auto& file : presetRoot().getChildFile(name_).findChildFiles(File::findFiles, false, "*.rekapreset")) names.add(file.getFileNameWithoutExtension());
    names.sortNatural();
    return names;
}

bool RekaProcessor::saveUserPreset(const String& name) {
    const auto file = presetFile(name);
    if (file == File() || !file.getParentDirectory().createDirectory()) return false;
    XmlElement xml("REKA_PRESET");
    xml.setAttribute("plugin", name_);
    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<RangedAudioParameter*>(parameter); ranged != nullptr && !isWiring(ranged->paramID)) {
            auto* item = xml.createNewChildElement("R");
            item->setAttribute("id", ranged->paramID);
            item->setAttribute("v", static_cast<double>(ranged->convertFrom0to1(ranged->getValue())));
        }
    if (!xml.writeTo(file)) return false;
    apvts.state.setProperty("preset", file.getFileNameWithoutExtension(), nullptr);
    return true;
}

bool RekaProcessor::loadUserPreset(const String& name) {
    const auto xml = parseXML(presetFile(name));
    if (xml == nullptr || !xml->hasTagName("REKA_PRESET") || xml->getStringAttribute("plugin") != name_) return false;
    markUndo();
    for (auto* parameter : getParameters())
        if (auto* ranged = dynamic_cast<RangedAudioParameter*>(parameter); ranged != nullptr && !isWiring(ranged->paramID)) {
            const auto* item = xml->getChildByAttribute("id", ranged->paramID); // absent (réglage plus récent) : valeur de départ
            const auto v = item != nullptr ? static_cast<float>(item->getDoubleAttribute("v")) : ranged->convertFrom0to1(ranged->getDefaultValue());
            if (std::isfinite(v)) setParameter(*ranged, ranged->convertTo0to1(v));
        }
    markUndo();
    apvts.state.setProperty("preset", name, nullptr);
    return true;
}

void RekaProcessor::deleteUserPreset(const String& name) {
    if (const auto file = presetFile(name); file.existsAsFile()) file.moveToTrash();
}

void RekaProcessor::applyPreset(int index) {
    if (!isPositiveAndBelow(index, static_cast<int>(presets_.size()))) return;
    const auto& preset = presets_[static_cast<size_t>(index)];
    markUndo();
    for (auto* parameter : getParameters()) {
        auto* ranged = dynamic_cast<RangedAudioParameter*>(parameter);
        if (ranged == nullptr || isWiring(ranged->paramID)) continue;
        float target = ranged->getDefaultValue();
        for (const auto& [id, v] : preset.values)
            if (ranged->paramID == id) target = ranged->convertTo0to1(v);
        setParameter(*ranged, target);
    }
    markUndo();
    apvts.state.setProperty("preset", preset.name, nullptr);
}

void RekaProcessor::swapAB() {
    const auto current = apvts.copyState();
    if (other_.isValid()) { // la première fois, B part d'une copie de A
        auto next = other_.createCopy();
        next.setProperty("largeur", current.getProperty("largeur"), nullptr);
        apvts.replaceState(next);
    }
    other_ = current;
    showingB_ = !showingB_;
}

bool RekaProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    const auto out = layouts.getMainOutputChannelSet();
    return layouts.getMainInputChannelSet() == out && (out == AudioChannelSet::stereo() || out == AudioChannelSet::mono());
}

void RekaProcessor::prepareToPlay(double sampleRate, int hostBlock) {
    maxBlock_ = std::max(32, hostBlock);
    work_.setSize(2, maxBlock_);
    dry_.setSize(2, maxBlock_);
    maxDelay_ = static_cast<int>(sampleRate * 0.05);
    dryDelay_.prepare(maxDelay_);
    bypassMix_.prepare(sampleRate, 10.0f);
    bypassMix_.snap(bypass_->getValue() > 0.5f ? 1.0f : 0.0f);
    prepareDsp(sampleRate, maxBlock_);
    setLatencySamples(dspLatency());
}

void RekaProcessor::timerCallback() {
    // Hors du thread audio : prévenir l'hôte peut le faire redémarrer le plugin.
    if (maxBlock_ > 0 && dspLatency() != getLatencySamples()) setLatencySamples(dspLatency());
}

void RekaProcessor::processBlock(AudioBuffer<float>& buffer, MidiBuffer&) {
    const ScopedNoDenormals noDenormals;
    const int channels = std::min(2, buffer.getNumChannels());
    if (channels == 0 || maxBlock_ == 0) return;
    const float bypassed = bypass_->getValue() > 0.5f ? 1.0f : 0.0f;
    const int latency = std::min(maxDelay_, dspLatency());

    for (int start = 0; start < buffer.getNumSamples(); start += maxBlock_) { // certains hôtes dépassent la taille annoncée
        const int count = std::min(maxBlock_, buffer.getNumSamples() - start);
        float* wet[2] = {work_.getWritePointer(0), work_.getWritePointer(1)};
        float* dry[2] = {dry_.getWritePointer(0), dry_.getWritePointer(1)};
        for (int ch = 0; ch < 2; ++ch) {
            const float* in = buffer.getReadPointer(std::min(ch, channels - 1), start);
            float peak = 0.0f;
            for (int i = 0; i < count; ++i) {
                // Un plugin placé avant peut envoyer n'importe quoi : un NaN resterait pour toujours dans les filtres.
                const float x = std::isfinite(in[i]) ? jlimit(-64.0f, 64.0f, in[i]) : 0.0f;
                wet[ch][i] = dry[ch][i] = x;
                peak = std::max(peak, std::abs(x));
            }
            auto& meter = inputPeak[static_cast<size_t>(ch)];
            meter.store(std::max(meter.load(std::memory_order_relaxed), peak), std::memory_order_relaxed);
        }

        processDsp(wet[0], wet[1], count);

        for (int i = 0; i < count; ++i) {
            dryDelay_.process(dry[0][i], dry[1][i], latency);
            const float mix = bypassMix_.next(bypassed);
            for (int ch = 0; ch < 2; ++ch) wet[ch][i] += mix * (dry[ch][i] - wet[ch][i]);
        }
        if (channels == 1) {
            FloatVectorOperations::add(wet[0], wet[1], count);
            FloatVectorOperations::multiply(wet[0], 0.5f, count);
        }
        for (int ch = 0; ch < channels; ++ch) buffer.copyFrom(ch, start, wet[ch], count);
        for (int ch = 0; ch < 2; ++ch) {
            const auto range = FloatVectorOperations::findMinAndMax(wet[std::min(ch, channels - 1)], count);
            auto& meter = outputPeak[static_cast<size_t>(ch)];
            meter.store(std::max({meter.load(std::memory_order_relaxed), -range.getStart(), range.getEnd()}), std::memory_order_relaxed);
        }
    }
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch) buffer.clear(ch, 0, buffer.getNumSamples());
}

void RekaProcessor::getStateInformation(MemoryBlock& data) {
    auto state = apvts.copyState();
    saveExtra(state);
    if (const auto xml = state.createXml()) copyXmlToBinary(*xml, data);
}

void RekaProcessor::setStateInformation(const void* data, int size) {
    if (const auto xml = getXmlFromBinary(data, size); xml != nullptr && xml->hasTagName(apvts.state.getType())) {
        auto state = ValueTree::fromXml(*xml);
        loadExtra(state);
        apvts.replaceState(state);
    }
}

} // namespace reka
