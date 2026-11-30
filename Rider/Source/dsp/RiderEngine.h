#pragma once
#include "RiderParams.h"
#include "RiderTuning.h"
#include <array>
#include <atomic>
#include <vector>

namespace rider {
// K-weighting (BS.1770) for one channel
struct KWeight {
    double b[2][3]{}, a[2][3]{}, z[2][2]{};
    void prepare(double fs);
    double run(double x) noexcept;
    void reset() noexcept { for (auto& s : z) s[0] = s[1] = 0; }
};

class RiderEngine {
public:
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const RiderParams& p) noexcept { pending = p; }
    void process(float* const* ch, int numCh, int n, const float* const* sc = nullptr, int scCh = 0) noexcept;
    void process(double* const* ch, int numCh, int n, const double* const* sc = nullptr, int scCh = 0) noexcept;
    int latencySamples() const noexcept { return latencyFor(pending); }
    int latencyFor(const RiderParams& p) const noexcept;
    void reset() noexcept;
    // published state (GUI / automation write)
    std::atomic<float> rideDb{0}, vocalDb{-120}, musicDb{-120}, targetEffDb{-21}, inPeakDb{-120}, outPeakDb{-120};
    std::atomic<bool> vocalActive{false}, musicConnected{false};
    struct HistPoint { float vocal, music, target, ride; bool active; };
    static constexpr int kHist = 4096;
    std::array<HistPoint, kHist> hist{}; std::atomic<int> histWrite{0};
private:
    template <typename T> void processT(T* const* io, int numCh, int n, const T* const* sc, int scCh) noexcept;
    double fs = 48000; int nch = 2;
    RiderParams pending, cur;
    KWeight kv[2], km[2];
    double msV = 0, msF = 0, msMs = 0, msMl = 0, ride = 0, rideS = 0, outS = 1, bypassMix = 0;
    int hang = 0; bool musicSeen = false; double musicCount = 0; bool first = true;
    std::vector<double> delay[2]; int dpos = 0;
    double hVocal = -120, hMusic = -120, hTarget = -21, hRide = 0; bool hActive = false; int hCount = 0, hLen = 480;
};
}
