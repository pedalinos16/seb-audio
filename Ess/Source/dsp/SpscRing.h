#pragma once
#include <array>
#include <atomic>
#include <cstddef>

namespace ess {
// Lock-free single-producer/single-consumer ring of trivially copyable items (drops when full).
template <typename T, size_t N>
class SpscRing {
public:
    bool push(const T& v) noexcept {
        const auto w = write.load(std::memory_order_relaxed), nx = (w + 1) % N;
        if (nx == read.load(std::memory_order_acquire)) return false;
        buf[w] = v; write.store(nx, std::memory_order_release); return true;
    }
    bool pop(T& v) noexcept {
        const auto r = read.load(std::memory_order_relaxed);
        if (r == write.load(std::memory_order_acquire)) return false;
        v = buf[r]; read.store((r + 1) % N, std::memory_order_release); return true;
    }
private:
    std::array<T, N> buf{};
    std::atomic<size_t> write{0}, read{0};
};
} // namespace ess
