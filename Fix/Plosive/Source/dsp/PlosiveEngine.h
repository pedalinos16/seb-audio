#pragma once
#include <array>
#include <atomic>
#include <vector>

// Fix Plosive: detects plosive pops (short low-frequency bursts that dominate the spectrum) on a 20-80 Hz band,
// compares them with the running LF background and lowers only the band below the frequency limit, with lookahead,
// for the duration of the pop. Complementary split: outside pops the output is the delayed input, bit for bit.
namespace fixplosive {
enum class Mode { Gentle = 0, Strong = 1 };
struct Params {
    double sensitivity = 50.0;   // 0..100 %
    double strength = 70.0;      // 0..100 %
    double freqLimitHz = 200.0;  // 50..500 Hz, upper edge of the reduced band
    Mode mode = Mode::Gentle;
    bool deltaOnly = false, bypass = false;
};

class PlosiveEngine {
public:
    void prepare(double sampleRate, int maxBlock, int numChannels);
    void setParams(const Params& p) noexcept { pending = p; }
    // evaluation hook: detect on the first n channels only, process all alike (a ground truth can ride along)
    void setAnalysisChannels(int n) noexcept { analysisCh = n; }
    void reset() noexcept;
    int latencySamples() const noexcept { return D; }
    void process(double* const* io, int numCh, int n) noexcept { processT(io, numCh, n); }
    void process(float* const* io, int numCh, int n) noexcept { processT(io, numCh, n); }
    // meters (audio thread writes, GUI reads)
    std::atomic<float> meterReductionDb { 0 }, meterLfDb { -120 }, meterBgDb { -120 }, meterVoiceDb { -120 };   // reduction: max since the GUI took it
    std::atomic<int> eventCount { 0 };
    // per-sample gain trace for tests (optional, filled when non-null and large enough)
    std::vector<float>* gainTrace = nullptr;
    // start of every event (input sample index), for the command line / evaluation (not used by the plug-in)
    std::vector<long>* eventLog = nullptr;
private:
    template <typename T> void processT(T* const* io, int numCh, int n) noexcept;
    struct Svf { double g = 0, k = 1.41421356, a1 = 0, a2 = 0, a3 = 0; double s1[2] {}, s2[2] {};
        void set(double fc, double q, double fs) noexcept;
        double lp(int c, double x) noexcept; double hp(int c, double x) noexcept; };
    double fs = 48000; int nch = 2, D = 480;
    Params cur, pending;
    Svf detHp[2], detLp[2], voiceHp, voiceLp, splitLp[2];   // detection (mono): HP 20 (2x = 4th order) + LP 80 LR4; splitLp = 4th-order HP at the limit, per channel
    double fastLf = 0, fastVoice = 0, bg = -70,   /* bg: LF background in dB */ aAtk = 0, aRel = 0, bgRise = 0, bgFall = 0, relCoef = 0, atkCoef = 0;
    double gainLin = 1.0, lastSplitHz = 0, typical = -25, typCoef = 0;
    // lookahead: delay line for audio, sliding minimum of the target gain over D samples
    std::array<std::vector<double>, 2> delay; int dPos = 0;
    std::vector<double> minVal; std::vector<long> minIdx; int qHead = 0, qTail = 0; long sampleIdx = 0;
    bool inEvent = false; int analysisCh = 2;
};
} // namespace fixplosive
