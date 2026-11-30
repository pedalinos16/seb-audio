#pragma once
// Fix Hum — every tuning constant in one place (see Fix/docs/behavior_targets.md, H1-H9).
namespace fixhum::tuning {

// ---- analysis / tracking (on a decimated copy of the input, mono sum)
inline constexpr double kAnalysisRate = 6000.0;   // Hz, target rate of the decimated analysis signal (harmonics up to 3 kHz)
inline constexpr int kTrackHarmonics = 3;         // harmonics used to measure the base frequency (phase drift per block; |df| < 1/(2 k T))
inline constexpr int kTrackHarmonicsLocked = 12;  // once locked, higher harmonics measure k times more precisely (|k df| < 1/(2T) holds)
inline constexpr double kBlockSec = 0.2;          // demodulator block (Hann-weighted, main lobe +-10 Hz; also the tracker update period)
inline constexpr int kHistoryBlocks = 16;          // 1.6 s of blocks: level / prominence / coherence statistics
inline constexpr double kProminenceTau = 1.0;     // s, smoothing of the hum prominence used for decisions
inline constexpr double kTrackTau = 0.5;          // s, time constant of the frequency tracker (slow tracking, H1)
inline constexpr int kTrackPairs = 4;             // only the newest block pairs measure the frequency (less lag)
inline constexpr double kTrackMaxStep = 0.04;     // Hz, once locked one block moves the estimate at most this far (mains hum drifts slowly)
inline constexpr double kAcquireMaxStep = 0.15;   // Hz, before lock (acquisition)
inline constexpr double kAcquireAgreeHz = 0.05;    // acquisition: measurements within this of the median ...
inline constexpr double kAcquireAgreeFraction = 0.6; // ... must carry this share of the weight to move the estimate
inline constexpr double kTrackMaxRate = 0.08;     // Hz/s, limit of the drift-rate estimate (alpha-beta tracker; 1 % / 60 s drift = 0.06 Hz/s)
inline constexpr double kMaxDeviation = 0.03;     // tracked frequency stays within ±3 % of 50 / 60 Hz
inline constexpr double kDetectDb = 6.0;          // mean line score of a family to count as hum
inline constexpr double kSwitchDb = 3.0;          // auto 50/60: the other family must be this much more prominent to switch
inline constexpr double kSwitchUnlockedDb = 1.5;  // ... while neither is locked yet (faster first decision)
inline constexpr double kHoldBelowDb = 3.0;       // below this prominence the tracker holds its frequency (no hum)

// ---- music protection (H7): a harmonic is notched only if it is a stationary narrow peak
// coherent fraction = |phase-aligned mean of the line's block values|^2 / mean power over the history (~0.6 Hz resolution).
// The demodulators run at exactly k * tracked f0, so a hum line sits at 0 Hz; only the residual tracking error
// (k * kCohOffsetHz + kCohOffsetMinHz) is compensated. A note off the harmonic, with vibrato or a changing level averages
// out -> low fraction. Limit: a perfectly steady tone at exactly k * f0 is indistinguishable from hum.
inline constexpr double kCohOffsetHz = 0.04;       // per harmonic number
inline constexpr double kCohOffsetMinHz = 0.05;
// before a family is locked its frequency may still be off by up to kMaxDeviation: compensation is then free (acquisition)
inline constexpr double kLineScoreCapDb = 30.0;   // line score = 10 log10(N * stationary / rest), capped; prominence = mean over the first 8
inline constexpr double kProtectEnterDb = -3.0;    // protect a line when its stationary component at exactly k * f is not
                                                   // significant (line score below this; noise / a note ~ 0 dB or less) ...
inline constexpr double kProtectReleaseDb = 1.0;   // ... and notch it again above (hysteresis: no depth flutter)
inline constexpr double kProtectReleaseSec = 1.2;  // ... only after staying above for this long (a voice gliding through a line looks stationary briefly)
inline constexpr double kProtectFadeSec = 1.0;   // fade of a notch being enabled / disabled; slow, depth flutter would smear the residual hum

// ---- notch bank
inline constexpr double kMaxNotchHz = 0.45;       // notches only below 0.45 * sample rate
// notch bandwidth of harmonic k = (k f0 / Q) / k^kQExponent: 0 = constant Q (very wide notches up high),
// 1 = constant bandwidth (too narrow for the k-times larger frequency error up high); 0.5 is the compromise
inline constexpr double kQExponent = 0.5;
inline constexpr double kCoefSmoothSec = 0.02;    // smoothing of notch frequency / depth changes (modulation-stable SVF)

// ---- linear-phase mode
inline constexpr double kFirSeconds = 1.36;       // FIR length (65536 taps at 44.1/48 kHz, latency ~0.7 s): a notch's response decays
                                                   // with exp(-pi * B * t), the kernel must hold several time constants for full depth
inline constexpr double kFirMinBwTimeConstants = 13.0;  // linear phase: notch bandwidth >= this / (pi * half kernel length);
                                                        // measured: 1.36 s kernel reaches -40 dB with >= 6 Hz wide notches
inline constexpr double kRedesignHz = 0.02;       // redesign the FIR when the tracked frequency moved this much
inline constexpr double kFirCrossfadeSec = 0.03;  // kernel crossfade
} // namespace fixhum::tuning
