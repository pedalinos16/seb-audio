#pragma once
// Audio-thread helper of the dynamics Mixing Assists: copies the plug-in input as interleaved L, R to the assist FIFO
// (R = 0 for a mono bus). Allocation free; `scratch` is a fixed buffer of the processor (>= 2 x frames per chunk).
#include <algorithm>
#include "../AnalyzerFifo.h"

namespace peq::assist {
inline void pushInterleaved(peq::AnalyzerFifo& fifo, const float* const* ch, int nch, int n, float* scratch, int scratchFloats) noexcept {
    if (nch <= 0 || scratchFloats < 2) return;
    const int chunk = scratchFloats / 2;
    for (int o = 0; o < n; o += chunk) {
        const int m = std::min(chunk, n - o);
        for (int i = 0; i < m; ++i) { scratch[2 * i] = ch[0][o + i]; scratch[2 * i + 1] = nch > 1 ? ch[1][o + i] : 0.0f; }
        fifo.push(scratch, 2 * m);
    }
}
} // namespace peq::assist
