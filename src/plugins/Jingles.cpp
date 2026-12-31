#include "Jingles.h"

#include "dsp/Leveler.h"

namespace reka {

using namespace juce;

Jingles::Jingles() {
    formats_.registerBasicFormats();
    for (int i = 0; i < count; ++i) names_.add({});
    startTimerHz(5);
}

std::unique_ptr<Jingles::Clip> Jingles::read(const File& file) const {
    // createReaderFor n'est pas const, mais ne change rien au gestionnaire.
    const std::unique_ptr<AudioFormatReader> reader(const_cast<AudioFormatManager&>(formats_).createReaderFor(file));
    if (reader == nullptr || reader->lengthInSamples < 1 || reader->sampleRate <= 0) return nullptr;
    const int length = static_cast<int>(std::min<int64>(reader->lengthInSamples, static_cast<int64>(maxSeconds * reader->sampleRate)));
    AudioBuffer<float> source(2, length);
    reader->read(&source, 0, length, 0, true, true);
    if (reader->numChannels == 1) source.copyFrom(1, 0, source, 0, 0, length);

    auto clip = std::make_unique<Clip>();
    clip->rate = rate_;
    const double ratio = reader->sampleRate / clip->rate;
    if (std::abs(ratio - 1.0) < 1.0e-6) {
        clip->audio = std::move(source);
    } else {
        MemoryAudioSource memory(source, false);
        ResamplingAudioSource resampler(&memory, false, 2);
        resampler.setResamplingRatio(ratio);
        const int out = static_cast<int>(length / ratio);
        clip->audio.setSize(2, out);
        resampler.prepareToPlay(512, clip->rate);
        for (int at = 0; at < out; at += 512) resampler.getNextAudioBlock({&clip->audio, at, std::min(512, out - at)});
    }
    // Tous les jingles au même volume.
    dsp::Leveler meter;
    meter.prepare(clip->rate);
    float loudest = dsp::silenceDb;
    for (int i = 0; i < clip->audio.getNumSamples(); ++i) {
        meter.next(clip->audio.getSample(0, i), clip->audio.getSample(1, i), false, 0);
        if (i % 4800 == 4799) loudest = std::max(loudest, meter.loudness());
    }
    if (loudest > -60.0f) clip->audio.applyGain(std::min(dsp::toGain(jlimit(-24.0f, 18.0f, -16.0f - loudest)), 0.8f / std::max(1.0e-6f, clip->audio.getMagnitude(0, clip->audio.getNumSamples()))));
    return clip;
}

bool Jingles::load(int pad, const File& file) {
    auto fresh = read(file);
    if (fresh == nullptr) return false;
    auto& p = pads_[static_cast<size_t>(pad)];
    {
        const SpinLock::ScopedLockType lock(lock_);
        std::swap(p.clip, fresh);
        p.position = -1;
        p.gain = 0;
    }
    const ScopedLock lock(namesLock_);
    names_.set(pad, file.getFullPathName());
    return true;
}

void Jingles::clear(int pad) {
    std::unique_ptr<Clip> old;
    {
        const SpinLock::ScopedLockType lock(lock_);
        std::swap(pads_[static_cast<size_t>(pad)].clip, old);
        pads_[static_cast<size_t>(pad)].position = -1;
    }
    const ScopedLock lock(namesLock_);
    names_.set(pad, {});
}

void Jingles::trigger(int pad) {
    auto& p = pads_[static_cast<size_t>(pad)];
    if (p.position.load() >= 0) {
        p.stop = true;
    } else {
        p.stop = false;
        p.position = 0;
    }
}

String Jingles::file(int pad) const {
    const ScopedLock lock(namesLock_);
    return names_[pad];
}

float Jingles::progress(int pad) const { // thread de l'interface, le seul à remplacer les sons
    const auto& p = pads_[static_cast<size_t>(pad)];
    const int at = p.position.load();
    return at < 0 || p.clip == nullptr ? 0.0f : static_cast<float>(at + 1) / static_cast<float>(p.clip->audio.getNumSamples());
}

void Jingles::restore(const StringArray& files) {
    const ScopedLock lock(namesLock_);
    for (int i = 0; i < count; ++i) names_.set(i, files[i]);
    pending_ = true;
}

StringArray Jingles::snapshot() const {
    const ScopedLock lock(namesLock_);
    return names_;
}

void Jingles::timerCallback() {
    bool all = false;
    StringArray names;
    {
        const ScopedLock lock(namesLock_);
        all = std::exchange(pending_, false);
        names = names_;
    }
    for (int i = 0; i < count; ++i) {
        const auto& clip = pads_[static_cast<size_t>(i)].clip;
        const bool wrongRate = clip != nullptr && std::abs(clip->rate - rate_.load()) > 0.5;
        if (!all && !wrongRate) continue;
        if (names[i].isEmpty()) clear(i);
        else if (!load(i, File(names[i])) && wrongRate) clear(i); // un fichier absent garde sa place : il reviendra peut-être
    }
}

void Jingles::render(float* left, float* right, int samples) {
    const SpinLock::ScopedTryLockType lock(lock_);
    if (!lock.isLocked()) return;
    const float step = static_cast<float>(1.0 / (0.008 * rate_.load(std::memory_order_relaxed)));
    for (auto& p : pads_) {
        int at = p.position.load();
        if (at < 0) continue;
        if (p.clip == nullptr) {
            p.position = -1;
            continue;
        }
        const int length = p.clip->audio.getNumSamples();
        const float* l = p.clip->audio.getReadPointer(0);
        const float* r = p.clip->audio.getReadPointer(1);
        if (at == 0) p.gain = 1.0f;
        const bool stopping = p.stop.load();
        for (int i = 0; i < samples && at < length; ++i, ++at) {
            if (stopping) p.gain = std::max(0.0f, p.gain - step);
            left[i] += l[at] * p.gain;
            right[i] += r[at] * p.gain;
        }
        p.position = at >= length || (stopping && p.gain <= 0.0f) ? -1 : at;
    }
}

} // namespace reka
