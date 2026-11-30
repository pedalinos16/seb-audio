#pragma once
#include <atomic>
#include <cstdint>

namespace fix {
// Single-writer seqlock: the audio thread publishes a small trivially-copyable struct, a background thread reads it.
template <typename T> class Seqlock {
public:
    void write(const T& v) noexcept {
        const auto s = seq.load(std::memory_order_relaxed);
        seq.store(s + 1, std::memory_order_relaxed); std::atomic_thread_fence(std::memory_order_release);
        data = v; std::atomic_thread_fence(std::memory_order_release);
        seq.store(s + 2, std::memory_order_release);
    }
    bool read(T& out, uint32_t& version) const noexcept {
        for (int i = 0; i < 32; ++i) {
            const auto a = seq.load(std::memory_order_acquire); if (a & 1u) continue;
            std::atomic_thread_fence(std::memory_order_acquire); out = data; std::atomic_thread_fence(std::memory_order_acquire);
            if (seq.load(std::memory_order_acquire) == a) { version = a; return true; }
        }
        return false;
    }
private:
    std::atomic<uint32_t> seq { 0 };
    T data {};
};
} // namespace fix
