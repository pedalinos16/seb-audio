#pragma once
#include "AnalogPrototype.h"
#include <array>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

namespace peq {

inline constexpr int kNumBandsMax = 24;

struct EqSnapshot {
    std::array<BandParams, kNumBandsMax> bands{};
    std::array<double, kNumBandsMax> dynDb{};
    bool stereo = true;
};

// Single-writer (audio thread) seqlock for the EQ snapshot read by the background thread.
class SnapshotExchange {
public:
    void write(const EqSnapshot& s) noexcept {
        const auto v = seq.load(std::memory_order_relaxed);
        seq.store(v + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        data = s;
        std::atomic_thread_fence(std::memory_order_release);
        seq.store(v + 2, std::memory_order_release);
    }
    // returns false if a consistent copy could not be taken
    bool read(EqSnapshot& out, uint32_t& version) const noexcept {
        for (int tries = 0; tries < 16; ++tries) {
            const auto a = seq.load(std::memory_order_acquire);
            if (a & 1u) continue;
            std::atomic_thread_fence(std::memory_order_acquire);
            out = data;
            std::atomic_thread_fence(std::memory_order_acquire);
            if (seq.load(std::memory_order_acquire) == a) { version = a; return true; }
        }
        return false;
    }
private:
    std::atomic<uint32_t> seq{0};
    EqSnapshot data;
};

// Three kernel slots shared between a background designer and the audio thread.
// The designer only writes into a slot that is neither published-latest nor in use by the audio thread.
class SlotExchange {
public:
    static constexpr int kSlots = 3;
    int acquireFreeSlot() const noexcept {
        const int l = latest.load(), u0 = inUse[0].load(), u1 = inUse[1].load();
        for (int s = 0; s < kSlots; ++s) if (s != l && s != u0 && s != u1) return s;
        return -1;
    }
    void publish(int s) noexcept { latest.store(s, std::memory_order_release); }
    int getLatest() const noexcept { return latest.load(std::memory_order_acquire); }
    void setInUse(int current, int fadingFrom) noexcept { inUse[0].store(current); inUse[1].store(fadingFrom); }
    void reset() noexcept { latest.store(-1); inUse[0].store(-1); inUse[1].store(-1); }
private:
    std::atomic<int> latest{-1};
    std::atomic<int> inUse[2]{-1, -1};
};

// Background thread that calls `job` periodically (every ~intervalMs) while running.
class KernelWorker {
public:
    ~KernelWorker() { stop(); }
    void start(std::function<void()> job, int intervalMs = 15);
    void stop();
    void poke() { cv.notify_one(); }
private:
    std::thread th;
    std::mutex m;
    std::condition_variable cv;
    std::atomic<bool> running{false};
};
} // namespace peq
