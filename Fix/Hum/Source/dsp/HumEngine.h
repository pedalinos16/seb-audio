#pragma once
#include <array>
#include <atomic>
#include <complex>
#include <vector>
#include "LinearPhaseFir.h"
#include "Seqlock.h"

// Fix Hum: tracked 50/60 Hz hum removal.
//  tracking: heterodyne demodulators at k*f (k = 1..N) and at the side bands (k+1/2)*f on a decimated mono copy;
//            the phase drift between 25 ms blocks gives the frequency error (PLL-like, slow), the levels give the
//            50-vs-60 decision and, per harmonic, whether it is a stationary narrow peak (music protection).
//  removal:  bank of TPT state-variable notches (modulation-stable, minimum phase, zero latency), or a linear-phase FIR
//            designed from the same responses on a background thread.
namespace fixhum {

inline constexpr int kMaxHarmonics = 40;
enum class Base { Auto = 0, Hz50 = 1, Hz60 = 2, Manual = 3 };

struct Params {
    Base base = Base::Auto;
    double manualHz = 50.0;
    int harmonics = 16;
    double fundamentalDb = 50.0;   // reduction at the fundamental
    double harmonicsDb = 40.0;     // reduction at the 2nd harmonic ...
    double slopeDbPerOct = 2.0;    // ... falling by this much per octave of harmonic number
    double q = 25.0;
    bool protect = false;          // option: leave lines without a stationary peak alone (notes on hum lines)
    bool linearPhase = false;
    bool deltaOnly = false;        // output the removed hum only
    bool bypass = false;
};

struct Status {
    double frequency = 50.0;       // tracked base frequency
    bool locked = false;           // hum detected
    int family = 50;
    double prominenceDb = 0;
    std::array<float, kMaxHarmonics> levelDb {};    // input level per harmonic (analysis rate, relative)
    std::array<float, kMaxHarmonics> appliedDb {};  // reduction currently applied per harmonic
    std::array<float, kMaxHarmonics> coherence {};  // stationarity per harmonic (0..1), drives protect
};

struct FirSnap { double f0 = 0, q = 25; int n = 0; std::array<double, kMaxHarmonics> depthDb {}; };

class HumEngine {
public:
    void prepare(double sampleRate, int maxBlock, int numChannels);
    ~HumEngine() { fir.stop(); }
    void setParams(const Params& p) noexcept { pending = p; }
    void setNonRealtime(bool offline) { fir.setOffline(offline); }
    // evaluation hook: analyse only the first n channels, filter all alike (a ground-truth signal can ride along)
    void setAnalysisChannels(int n) noexcept { analysisCh = n; }   // bounce / command line: linear-phase kernel designed inline
    void reset() noexcept;
    int latencySamples() const noexcept { return pending.linearPhase ? fir.latency() : 0; }
    void process(float* const* ch, int numCh, int n) noexcept { processT(ch, numCh, n); }
    void process(double* const* ch, int numCh, int n) noexcept { processT(ch, numCh, n); }
    Status status() const noexcept;
    double reductionDb(int k) const noexcept;   // target reduction of harmonic k (1-based) from the parameters
    static double notchMagnitude(double f, double fc, double gain, double q);   // analog prototype |H|
    static double notchQ(double q, int k);   // effective Q of harmonic k (1-based)

private:
    template <typename T> void processT(T* const* ch, int numCh, int n) noexcept;
    void analyse(double monoSample) noexcept;   // at the decimated rate
    void endBlock() noexcept;
    void updateNotches(int n) noexcept;
    double fs = 48000;
    int nch = 2;
    Params pending, cur;
    // decimation (4th-order Butterworth low-pass, 2 biquads)
    int decim = 8, decimCount = 0; double fsA = 6000;
    double lpB[2][3] {}, lpA[2][2] {}, lpZ[2][2] {};
    // demodulators: two families (50, 60), N harmonics + side bands
    struct Family {
        double base = 50, f = 50;
        std::array<std::complex<double>, kMaxHarmonics> osc {}, sideOsc {}, rot {}, sideRot {}, acc {}, sideAcc {}, loOsc {}, loRot {}, loAcc {};
        std::array<std::array<std::complex<double>, 64>, kMaxHarmonics> hist {};
        std::array<std::array<double, 64>, kMaxHarmonics> sideHist {};
        std::array<double, 64> histF {};   // mixing frequency used in each block
        double prominenceDb = 0, promSmooth = 0, rate = 0;   // rate: drift estimate in Hz/s
        std::array<double, kMaxHarmonics> peakDb {}, coherence {}, cohFree {}, levelDb {};
        void setFrequency(double f, double fsA) noexcept;
    } fam[2];
    int histPos = 0, histCount = 0, blockLen = 600, blockCount = 0;
    std::vector<double> blockWin;   // Hann weights of one analysis block
    int active = 0;                 // family in use (0 = 50 Hz, 1 = 60 Hz)
    bool locked = false;
    std::array<double, kMaxHarmonics> weight {};   // protection weight per harmonic (0..1, faded)
    // notch bank: TPT SVF per harmonic and channel
    struct Notch { double g = 0, k = 0, depth = 0; double s1[2] {}, s2[2] {}; double gT = 0, kT = 0, depthT = 0; };
    std::array<Notch, kMaxHarmonics> notch {};
    int activeNotches = 0;
    double coefStep = 0.01;
    // linear phase
    fix::LinearPhaseFir fir;
    fix::Seqlock<FirSnap> firX; FirSnap lastDesigned;   // audio thread -> FIR designer
    std::vector<double> dry[2];
    std::vector<double> delayLine[2]; int delayPos = 0;  // input delayed by the FIR latency (delta / bypass in linear phase)
    std::atomic<double> statFreq { 50 }, statProm { 0 };
    std::atomic<bool> statLocked { false };
    std::atomic<int> statFamily { 50 };
    int analysisCh = 2;
    std::array<bool, kMaxHarmonics> protecting {};
    std::array<int, kMaxHarmonics> releaseCount {};
    std::array<std::atomic<float>, kMaxHarmonics> statLevel {}, statApplied {}, statCoh {};
};
} // namespace fixhum
