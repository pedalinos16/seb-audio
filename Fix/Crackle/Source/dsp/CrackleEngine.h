#pragma once
#include <array>
#include <atomic>
#include <vector>
#include "ClickEngine.h"

// Fix Crackle: dense, low-level crackle (vinyl, old transfers). Cascade of up to three click passes tuned for many
// very short events (max 0.3 ms, no widening): every pass finds what the louder crackle masked in the pass before.
// Quality = number of active passes (Low 1 / Medium 2 / High 3); the latency is that of three passes in every case,
// so switching quality never changes the reported latency (inactive passes only delay).
namespace fixcrackle {
enum class Quality { Low = 0, Medium = 1, High = 2 };
struct Params {
    double amount = 60.0;        // 0..100 %: how readily small events count as crackle
    Quality quality = Quality::Medium;
    bool link = true, deltaOnly = false, bypass = false;
};

class CrackleEngine {
public:
    static constexpr int kPasses = 3;
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const Params& p) noexcept { pending = p; }
    void reset() noexcept;
    int latencySamples() const noexcept { return latency; }
    void process(double* const* io, int numCh, int n) noexcept { processT(io, numCh, n); }
    void process(float* const* io, int numCh, int n) noexcept { processT(io, numCh, n); }
    int totalRepairs() const noexcept { int s = 0; for (auto& p : pass) s += p.totalRepairs.load(); return s; }
    std::atomic<float> repairsPerSecond { 0 }, inPeakDb { -120 }, outPeakDb { -120 };
    static double sensitivityFor(double amount) noexcept;
private:
    template <typename T> void processT(T* const* io, int numCh, int n) noexcept;
    fixclick::Params passParams(int k) const noexcept;
    std::array<fixclick::ClickEngine, kPasses> pass;
    Params cur, pending;
    double fs = 48000; int nch = 2, latency = 0, maxBlock = 512;
    std::array<std::vector<double>, 2> dry, work;   // dry: input delayed by the latency (output crackle only)
    int dPos = 0; long processed = 0, windowStart = 0; int windowRepairs = 0;
};
} // namespace fixcrackle
