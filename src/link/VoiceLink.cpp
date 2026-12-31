#include "VoiceLink.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <random>
#include <string>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace reka {

namespace {

using Slot = std::atomic<std::uint64_t>;
constexpr std::uint32_t staleMs = 150;

// La zone reste ouverte tant que le plugin est chargé. Neuve, elle est remplie de zéros par le système.
Slot* openShared() {
    static Slot local[VoiceLink::channels]; // repli : le lien marche au moins entre plugins du même type
    constexpr size_t bytes = sizeof(Slot) * VoiceLink::channels;
#ifdef _WIN32
    if (HANDLE map = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, bytes, "Local\\RekaVoiceLink1"))
        if (void* view = MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, bytes)) return static_cast<Slot*>(view);
#else
    const std::string name = "/reka-voice-link-1-" + std::to_string(getuid());
    const int file = shm_open(name.c_str(), O_RDWR | O_CREAT, 0600);
    if (file >= 0) {
        void* view = ftruncate(file, bytes) == 0 ? mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0) : MAP_FAILED;
        close(file);
        if (view != MAP_FAILED) return static_cast<Slot*>(view);
    }
#endif
    return local;
}

// Horloge commune à tous les processus de la machine.
std::uint32_t nowMs() {
    using namespace std::chrono;
    return static_cast<std::uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

// Une case : heure (32 bits), auteur (16 bits), niveau en centièmes de dB décalé de 200 dB (16 bits).
struct Entry {
    std::uint32_t time;
    std::uint16_t writer;
    float levelDb;
    bool fresh;
};

Entry unpack(std::uint64_t raw) {
    const auto time = static_cast<std::uint32_t>(raw >> 32);
    return {time, static_cast<std::uint16_t>(raw >> 16), static_cast<float>(raw & 0xffff) / 100.0f - 200.0f,
            raw != 0 && nowMs() - time < staleMs};
}

int clampChannel(int channel) { return std::clamp(channel, 0, VoiceLink::channels - 1); }

} // namespace

VoiceLink::VoiceLink() {
    static Slot* const shared = openShared();
    slots_ = shared;
    id_ = static_cast<std::uint16_t>(std::random_device{}() % 65535u + 1u);
}

void VoiceLink::publish(int channel, float levelDb) {
    auto& slot = slots_[clampChannel(channel)];
    levelDb = std::isfinite(levelDb) ? std::clamp(levelDb, -120.0f, 40.0f) : -120.0f;
    const Entry current = unpack(slot.load(std::memory_order_relaxed));
    if (current.fresh && current.writer != id_ && current.levelDb > levelDb) return;
    const auto level = static_cast<std::uint64_t>(std::lround((levelDb + 200.0f) * 100.0f));
    slot.store(static_cast<std::uint64_t>(nowMs()) << 32 | static_cast<std::uint64_t>(id_) << 16 | level, std::memory_order_relaxed);
}

float VoiceLink::read(int channel) const {
    const Entry entry = unpack(slots_[clampChannel(channel)].load(std::memory_order_relaxed));
    return entry.fresh ? entry.levelDb : -120.0f;
}

bool VoiceLink::isAlive(int channel) const {
    return unpack(slots_[clampChannel(channel)].load(std::memory_order_relaxed)).fresh;
}

} // namespace reka
