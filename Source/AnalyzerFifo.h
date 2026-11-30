#pragma once
#include <juce_core/juce_core.h>
#include <array>

namespace peq {
// Single-producer (audio) / single-consumer (GUI) lock-free sample FIFO. Drops when full.
class AnalyzerFifo {
public:
    static constexpr int kSize = 1 << 16;
    void push(const float* x, int n) noexcept {
        int s1, n1, s2, n2; fifo.prepareToWrite(n, s1, n1, s2, n2);
        if (n1 > 0) std::copy(x, x + n1, buf.begin() + s1);
        if (n2 > 0) std::copy(x + n1, x + n1 + n2, buf.begin() + s2);
        fifo.finishedWrite(n1 + n2);
    }
    int pull(float* dst, int maxN) noexcept {
        int s1, n1, s2, n2; fifo.prepareToRead(juce::jmin(maxN, fifo.getNumReady()), s1, n1, s2, n2);
        std::copy(buf.begin() + s1, buf.begin() + s1 + n1, dst);
        std::copy(buf.begin() + s2, buf.begin() + s2 + n2, dst + n1);
        fifo.finishedRead(n1 + n2); return n1 + n2;
    }
private:
    juce::AbstractFifo fifo { kSize };
    std::array<float, kSize> buf {};
};
} // namespace peq
