#pragma once
// Fix Noise — every tuning constant in one place (see Fix/docs/behavior_targets.md, N1-N4).
namespace fixnoise::tuning {
inline constexpr int kFftOrder = 11;              // 2048 at 44.1 / 48 kHz (+1 per rate doubling); hop = FFT / 4
// ---- noise estimate: minimum statistics (Martin 2001, simplified: fixed smoothing)
inline constexpr double kPsdSmooth = 0.85;        // recursive smoothing of the periodogram
inline constexpr double kMinWindowSec = 3.0;      // minimum search window ...
inline constexpr int kSubWindows = 6;             // ... in this many sub-windows (faster tracking of rising noise)
inline constexpr double kMinBias = 1.6;           // bias compensation of the minimum (presence decision only)
inline constexpr double kPresenceRatio = 3.0;      // smoothed power above bias x minimum by this: signal present (MCRA)
inline constexpr double kPresenceSmooth = 0.2;    // smoothing of the presence indicator per frame
inline constexpr double kNoiseCap = 1.2;          // ... but at most this x the bias-compensated minimum (sustained music)
inline constexpr double kNoiseOver = 1.4;         // noise estimate x this (the gated average sits low; stable gains)
inline constexpr double kNoiseSmooth = 0.98;      // noise estimate: recursive average where signal is absent (~0.2 s)           // bias compensation of the minimum (calibrated: N2)
// ---- gain: decision-directed a-priori SNR (Ephraim-Malah), log-spectral-amplitude estimator
inline constexpr double kDdAlphaAt0 = 0.92, kDdAlphaAt100 = 0.99;   // artifact control 0..100 %
inline constexpr double kXiMinDbAt0 = -15.0, kXiMinDbAt100 = -25.0;
inline constexpr int kFreqSmoothBinsAt100 = 4;    // gain smoothing across frequency (half width, bins)
inline constexpr double kReleaseAt0 = 0.0, kReleaseAt100 = 0.6;    // gain may fall per frame at most to this x the last (0 = free)
// ---- speech presence (OM-LSA, Cohen): where the local a-priori SNR shows no signal the gain goes to the floor
inline constexpr int kLocalBins = 8;              // local a-priori SNR: smoothed over +-8 bins ...
inline constexpr double kLocalTimeSmooth = 0.92;   // ... and over time
inline constexpr double kXiAbsentDb = -10.0, kXiPresentDb = -5.0;   // local SNR below: signal absent (q -> qMax); above: present
inline constexpr double kQMax = 0.95;
// ---- tonal handling: profile peaks above the smooth noise envelope
inline constexpr int kEnvelopeBins = 31;          // median filter width for the noisy envelope (~700 Hz at 48 kHz)
inline constexpr double kTonalRatio = 4.0;        // profile / envelope above this = tonal component
// ---- reduction curve: 8 points, log-spaced
inline constexpr double kCurveHz[8] = { 100, 200, 400, 800, 1600, 3200, 6400, 12800 };
} // namespace fixnoise::tuning
