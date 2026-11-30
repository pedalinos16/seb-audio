#pragma once
// Fix Clip — every tuning constant in one place (see Fix/docs/behavior_targets.md, L1-L3).
namespace fixclip::tuning {
inline constexpr int kFrame = 1024;            // samples committed per frame (x rate multiplier) ...
inline constexpr int kContext = 1024;          // ... with this much signal on each side for the model
inline constexpr int kOrder = 64;              // AR order at 44.1 / 48 kHz (x rate multiplier, capped)
inline constexpr int kMinRun = 2;              // auto: equal samples at the running peak in a row = a flat top (a lone peak is not)
inline constexpr double kFlatTol = 1e-7;       // relative tolerance of "equal" (digital clipping is exactly flat)
inline constexpr double kMaxRestore = 4.0;     // a restored sample may exceed its clipped value by at most this factor (+12 dB)
inline constexpr double kAutoWindowSec = 1.0;  // auto threshold: the clip level is the peak of the last second ...
inline constexpr double kAutoMarginDb = 0.01;  // ... minus this (samples "at" the clip level)
inline constexpr double kAutoMinLevelDb = -40.0;   // no clip detection below this peak level (silence)
inline constexpr int kActiveSetIters = 6;      // constraint passes per solve (samples below the clip level are pinned to it)
inline constexpr double kRegularisation = 1e-4;    // white-noise floor of the AR models
inline constexpr double kAutoGainMarginDb = 0.3;   // headroom kept below 0 dBFS
} // namespace fixclip::tuning
