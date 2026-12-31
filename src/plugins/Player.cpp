#include "Player.h"

#include "dsp/Leveler.h"

namespace reka {

using namespace juce;

struct Player::Track {
    Track(AudioFormatReader* reader, TimeSliceThread& thread)
        : rate(reader->sampleRate), length(reader->lengthInSamples), source(reader, true),
          buffered(&source, thread, false, static_cast<int>(rate * 2.0), 2, false), resampled(&buffered, false, 2) {}

    void prepare(double hostRate, int block) {
        ratio = rate / hostRate;
        resampled.setResamplingRatio(ratio);
        resampled.prepareToPlay(block, hostRate);
    }

    double rate, ratio = 1.0;
    float gain = 1.0f;      // ramène tous les morceaux au même volume
    float fade = 0.0f;      // 0 à 1, avant la courbe de fondu
    float fadeStep = 1.0f;  // par échantillon
    std::atomic<bool> done{false};
    int64 length;
    AudioFormatReaderSource source;
    BufferingAudioSource buffered;
    ResamplingAudioSource resampled;
};

// Volume perçu du morceau, d'après dix extraits d'une seconde répartis sur sa durée. -120 si inconnu.
static float measure(AudioFormatReader& reader) {
    const int second = static_cast<int>(reader.sampleRate);
    AudioBuffer<float> part(2, second);
    double sum = 0, loud = 0;
    std::vector<double> powers;
    for (int k = 0; k < 10; ++k) {
        const int64 at = (reader.lengthInSamples - second) * (2 * k + 1) / 20;
        if (at < 0) break;
        reader.read(&part, 0, second, at, true, true);
        dsp::Leveler meter;
        meter.prepare(reader.sampleRate);
        const float* l = part.getReadPointer(0);
        const float* r = reader.numChannels > 1 ? part.getReadPointer(1) : l;
        for (int i = 0; i < second; ++i) meter.next(l[i], r[i], false, 0);
        if (meter.loudness() > -60.0f) powers.push_back(std::pow(10.0, static_cast<double>(meter.loudness()) * 0.1));
    }
    if (powers.empty()) return dsp::silenceDb;
    for (double p : powers) sum += p;
    int kept = 0;
    for (double p : powers) // les introductions et les silences ne comptent pas (porte relative de 10 dB)
        if (p > 0.1 * sum / static_cast<double>(powers.size())) loud += p, ++kept;
    return static_cast<float>(10.0 * std::log10(loud / kept));
}

Player::Player() {
    formats_.registerBasicFormats();
    reader_.startThread();
    startTimerHz(30);
}

Player::~Player() {
    stopTimer();
    track_.reset();
    leaving_.reset(); // avant le thread qui remplit ses tampons
    reader_.stopThread(2000);
}

void Player::add(const StringArray& paths) {
    const bool wasEmpty = files_.isEmpty();
    const auto wanted = wildcard();
    for (const auto& path : paths) {
        const File file(path);
        if (file.isDirectory()) {
            auto found = file.findChildFiles(File::findFiles, true, wanted);
            std::sort(found.begin(), found.end(), [](const File& a, const File& b) { return a.getFullPathName().compareNatural(b.getFullPathName()) < 0; });
            for (const auto& child : found) files_.addIfNotAlreadyThere(child.getFullPathName());
        } else if (file.existsAsFile() && formats_.findFormatForFileExtension(file.getFileExtension()) != nullptr) {
            files_.addIfNotAlreadyThere(file.getFullPathName());
        }
    }
    if (wasEmpty && !files_.isEmpty()) load(0, false);
    publish();
}

void Player::remove(int row) {
    if (!isPositiveAndBelow(row, files_.size())) return;
    files_.remove(row);
    if (row < current_) {
        --current_;
    } else if (row == current_) {
        const bool wasPlaying = isPlaying();
        current_ = -1;
        load(std::min(row, files_.size() - 1), wasPlaying);
    }
    publish();
}

void Player::clear() {
    files_.clear();
    load(-1, false);
    publish();
}

void Player::play(int row) {
    load(row, true);
    publish();
}

void Player::setPlaying(bool on) {
    if (on && current_ < 0 && !files_.isEmpty()) load(0, true);
    else playing_ = on && current_ >= 0;
}

void Player::next(int step) {
    if (files_.isEmpty()) return;
    if (step < 0 && position() > 3.0) { // comme partout : d'abord le début du morceau
        seek(0);
        return;
    }
    int row = current_ + step;
    if (shuffle() && files_.size() > 1) {
        do row = random_.nextInt(files_.size());
        while (row == current_);
    }
    load((row + files_.size()) % files_.size(), isPlaying());
    publish();
}

void Player::seek(double seconds) {
    const SpinLock::ScopedLockType lock(trackLock_);
    if (track_ == nullptr) return;
    track_->buffered.setNextReadPosition(jlimit<int64>(0, track_->length, static_cast<int64>(seconds * track_->rate)));
    track_->resampled.flushBuffers();
    finished_ = false;
    position_ = seconds;
}

void Player::load(int row, bool start, double fadeSeconds) {
    std::unique_ptr<Track> fresh;
    // Un fichier déplacé ou illisible est sauté, sans tourner en rond.
    for (int tries = 0; tries < files_.size() && isPositiveAndBelow(row, files_.size()); ++tries) {
        if (std::unique_ptr<AudioFormatReader> reader{formats_.createReaderFor(File(files_[row]))};
            reader != nullptr && reader->lengthInSamples > 0 && reader->sampleRate > 0) {
            const float loudness = evenVolume() ? measure(*reader) : dsp::silenceDb;
            fresh = std::make_unique<Track>(reader.release(), reader_);
            if (loudness > -60.0f) fresh->gain = dsp::toGain(jlimit(-18.0f, 12.0f, -18.0f - loudness));
            fresh->prepare(rate_, maxBlock_);
            break;
        }
        row = (row + 1) % files_.size();
    }
    current_ = fresh != nullptr ? row : -1;
    const bool blend = isPlaying() && start && fresh != nullptr;
    const auto fadeStep = static_cast<float>(1.0 / (std::max(0.02, fadeSeconds) * rate_));
    if (fresh != nullptr) fresh->fadeStep = blend ? fadeStep : 1.0f;
    playing_ = false;
    position_ = 0;
    length_ = fresh != nullptr ? static_cast<double>(fresh->length) / fresh->rate : 0.0;
    {
        const SpinLock::ScopedLockType lock(trackLock_);
        std::swap(track_, fresh);
        if (blend && fresh != nullptr) {
            fresh->fadeStep = fadeStep;
            std::swap(leaving_, fresh);
        }
        finished_ = false;
        playing_ = start && track_ != nullptr;
    }
} // l'ancien morceau est libéré ici, jamais sur le thread audio

void Player::timerCallback() {
    StringArray list;
    int row = -1;
    bool restored = false;
    {
        const ScopedLock lock(listLock_);
        if (std::exchange(hasPending_, false)) {
            list = pending_;
            row = pendingCurrent_;
            restored = true;
        }
    }
    if (restored) {
        files_ = list;
        load(files_.isEmpty() ? -1 : jlimit(0, files_.size() - 1, row), false);
        publish();
    }
    if (leaving_ != nullptr && leaving_->done.load()) {
        std::unique_ptr<Track> old;
        const SpinLock::ScopedLockType lock(trackLock_);
        std::swap(old, leaving_);
    }
    // Enchaînement : le suivant démarre un peu avant la fin, sauf s'il n'y en a pas.
    const double blend = std::min(crossfade(), length() * 0.4);
    const bool hasNext = loop() == Loop::All || shuffle() || current_ + 1 < files_.size();
    if (blend > 0.05 && isPlaying() && !finished_.load() && length() - position() < blend && loop() != Loop::One && hasNext && files_.size() > 1) {
        int following = (current_ + 1) % files_.size();
        if (shuffle()) {
            do following = random_.nextInt(files_.size());
            while (following == current_);
        }
        load(following, true, blend);
        publish();
        return;
    }
    if (!finished_.exchange(false)) return;
    if (loop() == Loop::One) {
        seek(0);
    } else if (shuffle() || current_ + 1 < files_.size() || loop() == Loop::All) {
        next(1);
    } else {
        load(0, false); // fin de la liste : prêt à recommencer
        publish();
    }
}

void Player::publish() {
    const ScopedLock lock(listLock_);
    if (hasPending_) return; // une restauration attend : elle est plus récente
    saved_ = files_;
    savedCurrent_ = current_;
}

void Player::restore(const StringArray& files, int current) {
    const ScopedLock lock(listLock_);
    pending_ = saved_ = files;
    pendingCurrent_ = savedCurrent_ = current;
    hasPending_ = true;
}

StringArray Player::snapshot(int& current) const {
    const ScopedLock lock(listLock_);
    current = savedCurrent_;
    return saved_;
}

void Player::prepare(double sampleRate, int maxBlock) {
    const SpinLock::ScopedLockType lock(trackLock_);
    rate_ = sampleRate;
    maxBlock_ = maxBlock;
    if (track_ != nullptr) track_->prepare(sampleRate, maxBlock);
    leaving_.reset(); // l'audio est arrêté ici
    scratch_.setSize(2, maxBlock);
}

bool Player::mix(Track& track, AudioBuffer<float>& out, int count, float target, float step) {
    // Disque lent : on attend sans avancer, plutôt que de sauter un bout du morceau.
    const AudioSourceChannelInfo needed(nullptr, 0, static_cast<int>(std::ceil(count * track.ratio)) + 4);
    if (!track.buffered.waitForNextAudioBlockReady(needed, 0)) return false;
    track.resampled.getNextAudioBlock({&scratch_, 0, count});
    float fade = track.fade;
    for (int ch = 0; ch < 2; ++ch) {
        fade = track.fade;
        const float* in = scratch_.getReadPointer(ch);
        float* data = out.getWritePointer(ch);
        for (int i = 0; i < count; ++i) {
            fade = target > fade ? std::min(target, fade + step) : std::max(target, fade - step);
            data[i] += in[i] * track.gain * std::sin(fade * MathConstants<float>::halfPi); // puissance constante
        }
    }
    track.fade = fade;
    return true;
}

void Player::render(AudioBuffer<float>& out, int count) {
    out.clear(0, count);
    const SpinLock::ScopedTryLockType lock(trackLock_);
    if (!lock.isLocked()) return;
    const float quick = static_cast<float>(1.0 / (0.012 * rate_)); // pause et reprise en 12 ms
    const bool playing = playing_.load();

    if (leaving_ != nullptr && !leaving_->done.load()) {
        mix(*leaving_, out, count, 0.0f, playing ? leaving_->fadeStep : quick);
        if (leaving_->fade <= 0.0f || leaving_->buffered.getNextReadPosition() >= leaving_->length) leaving_->done = true;
    }
    if (track_ == nullptr) return;
    const float target = playing && !finished_.load() ? 1.0f : 0.0f;
    if (target == 0.0f && track_->fade <= 0.0f) return;
    if (!mix(*track_, out, count, target, target > 0.0f ? std::min(quick, track_->fadeStep) : quick)) return;
    if (track_->fade >= 1.0f) track_->fadeStep = 1.0f; // enchaînement fini : la prochaine pause sera courte
    const int64 at = track_->buffered.getNextReadPosition();
    position_ = std::min(length_.load(), static_cast<double>(at) / track_->rate);
    if (at >= track_->length) finished_ = true;
}

} // namespace reka
