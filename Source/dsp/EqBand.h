#pragma once
#include "SectionDesign.h"
#include <array>
#include <vector>

namespace peq {

inline constexpr int kSubBlock = 16;          // base-rate samples per coefficient update
inline constexpr int kMaxOversampling = 4;
inline constexpr int kMaxInternalBlock = kSubBlock * kMaxOversampling;

// Linear ramp updated once per sub-block (values in log-Hz / dB / log-Q domain).
struct Ramp {
    double cur = 0, target = 0, step = 0; int left = 0;
    void reset(double v) { cur = target = v; left = 0; step = 0; }
    void setTarget(double v, int steps) {
        if (!(v < target || v > target)) return;
        target = v; left = steps; step = (target - cur) / steps;
    }
    bool advance() { if (left <= 0) return false; if (--left == 0) cur = target; else cur += step; return true; }
};

// One cascade of SVF sections for a fixed structure (type/slope/placement/enabled).
class BandChain {
public:
    void configure(const BandParams& structure, double internalFs);
    // design coefficients for the given smoothed values; interpolation runs from the previous set
    void updateCoeffs(double freq, double gainDb, double q, bool snap);
    void reset();
    void process(double* L, double* R, int n, bool stereo) noexcept;
    const BandParams& structure() const noexcept { return st; }
    // opt-in (allocates; call outside the audio thread): cache coefficients on a gain grid (stepDb) for a fixed freq/q and
    // interpolate between grid points. Used by dynamic processors whose filters only move in gain. 0 dB stays exact.
    void enableGainCache(double stepDb);

private:
    void designInto(std::array<SvfCoeffs, kMaxSections>& dst, double freq, double gainDb, double q) const;
    void runSections(double* x, int n, int ch) noexcept;
    BandParams st;
    double fs = 0.0;
    DesignGrid grid;
    int numSections = 0;
    bool dirty = true;
    double lastF = 0, lastG = 0, lastQ = 0;
    std::array<SvfCoeffs, kMaxSections> from{}, to{};
    double ic1[2][kMaxSections]{}, ic2[2][kMaxSections]{};
    std::array<double, kMaxInternalBlock> tmpM{}, tmpS{};
    double cacheStep = 0, cacheF = -1, cacheQ = -1; int cacheN = 0, stableUpdates = 0;
    std::vector<std::array<SvfCoeffs, kMaxSections>> cache; std::vector<unsigned char> cacheOk;
};

class EqBand {
public:
    void prepare(double internalFs, double baseFs);
    void setTarget(const BandParams& p) noexcept { pending = p; }
    void setDynOffset(double db) noexcept { dynOffset = db; }
    const BandParams& target() const noexcept { return pending; }
    // processes one internal sub-block in place
    void process(double* L, double* R, int n, bool stereo) noexcept;
    void reset();
    void enableGainCache(double stepDb) { chains[0].enableGainCache(stepDb); chains[1].enableGainCache(stepDb); }
    bool isIdle() const noexcept { return !chains[active].structure().enabled && !fading; }

private:
    static bool sameStructure(const BandParams& a, const BandParams& b) noexcept {
        return a.enabled == b.enabled && a.type == b.type && a.slopeDbPerOct == b.slopeDbPerOct && a.placement == b.placement;
    }
    BandParams pending;
    BandChain chains[2];
    int active = 0;
    bool fading = false; int fadePos = 0, fadeLen = 1;
    Ramp logF, gain, logQ;
    int rampSteps = 1;
    double fsInt = 176400.0;
    bool first = true;
    double dynOffset = 0, lastDynOffset = 0;
    std::array<double, kMaxInternalBlock> aL{}, aR{};
};

} // namespace peq
