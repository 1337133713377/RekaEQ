#include "Player.h"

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
    int64 length;
    AudioFormatReaderSource source;
    BufferingAudioSource buffered;
    ResamplingAudioSource resampled;
};

Player::Player() {
    formats_.registerBasicFormats();
    reader_.startThread();
    startTimerHz(30);
}

Player::~Player() {
    stopTimer();
    track_.reset(); // avant le thread qui remplit ses tampons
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

void Player::load(int row, bool start) {
    std::unique_ptr<Track> fresh;
    // Un fichier déplacé ou illisible est sauté, sans tourner en rond.
    for (int tries = 0; tries < files_.size() && isPositiveAndBelow(row, files_.size()); ++tries) {
        if (std::unique_ptr<AudioFormatReader> reader{formats_.createReaderFor(File(files_[row]))};
            reader != nullptr && reader->lengthInSamples > 0 && reader->sampleRate > 0) {
            fresh = std::make_unique<Track>(reader.release(), reader_);
            fresh->prepare(rate_, maxBlock_);
            break;
        }
        row = (row + 1) % files_.size();
    }
    current_ = fresh != nullptr ? row : -1;
    playing_ = false;
    position_ = 0;
    length_ = fresh != nullptr ? static_cast<double>(fresh->length) / fresh->rate : 0.0;
    {
        const SpinLock::ScopedLockType lock(trackLock_);
        std::swap(track_, fresh);
        finished_ = false;
    }
    ++trackNumber;
    playing_ = start && current_ >= 0;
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
}

void Player::render(AudioBuffer<float>& out, int count) {
    out.clear(0, count);
    const SpinLock::ScopedTryLockType lock(trackLock_);
    if (!lock.isLocked() || track_ == nullptr) {
        fade_ = 0.0f;
        return;
    }
    const float target = playing_.load() && !finished_.load() ? 1.0f : 0.0f;
    if (target == 0.0f && fade_ < 0.001f) {
        fade_ = 0.0f;
        return;
    }
    const AudioSourceChannelInfo info(&out, 0, count);
    // Disque lent : on attend sans avancer, plutôt que de sauter un bout du morceau.
    const AudioSourceChannelInfo needed(nullptr, 0, static_cast<int>(std::ceil(count * track_->ratio)) + 4);
    if (!track_->buffered.waitForNextAudioBlockReady(needed, 0)) {
        fade_ = 0.0f;
        return;
    }
    track_->resampled.getNextAudioBlock(info);
    const float step = static_cast<float>(1.0 / (0.012 * rate_)); // pause et reprise en 12 ms
    float fade = fade_;
    for (int ch = 0; ch < 2; ++ch) {
        fade = fade_;
        float* data = out.getWritePointer(ch);
        for (int i = 0; i < count; ++i) {
            fade = target > fade ? std::min(target, fade + step) : std::max(target, fade - step);
            data[i] *= fade;
        }
    }
    fade_ = fade;
    const int64 at = track_->buffered.getNextReadPosition();
    position_ = std::min(length_.load(), static_cast<double>(at) / track_->rate);
    if (at >= track_->length) finished_ = true;
}

} // namespace reka
