#pragma once
// Bands — central tuning (calibrated against reference bounces, tools/calibration).
// Expand: gain = -(1 - 1/Ratio) x kExpandSlopeMul x knee(T + kExpandThreshOffsetDb - L), at most Range.
//   Measured on a pink staircase (200 Hz - 2 kHz band, threshold -40 dB, ratio 2, knee 24 dB): the reference starts
//   expanding ~15 dB lower and with ~0.4 dB/dB instead of 1 dB/dB (fit within 0.1 dB rms).
namespace bands {
inline constexpr double kExpandSlopeMul = 0.81, kExpandThreshOffsetDb = -14.9;
}
