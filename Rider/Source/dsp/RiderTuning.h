#pragma once
// Rider — central tuning file.
namespace rider {
struct SpeedTuning { const char* name; double detectMs, rideMs, maxRateDbPerS, hangMs; };
inline constexpr SpeedTuning kSpeeds[2] = {
    { "Slow", 300.0, 400.0, 30.0, 250.0 },   // detector RMS window, ride smoothing, max fader speed, detector hang time
    { "Fast",  80.0, 100.0, 90.0, 120.0 },
};
inline constexpr double kDetectBelowTargetDb = 18.0;   // vocal present if level > target - this - vocal sensitivity
inline constexpr double kMusicShortMs = 400.0, kMusicLongMs = 30000.0;  // music level windows (long = song average)
inline constexpr double kMusicMaxShiftDb = 12.0;
// decay guard: the fader only rides while a fast detector (kFastMs) is within kDecayGuardDb of the main detector, so the
// tail of a phrase (level falling into a pause) is never ridden up
inline constexpr double kFastMs = 20.0, kDecayGuardDb = 6.0;       // cap of the music-driven target shift
inline constexpr double kFaderRangeDb = 24.0;          // rider fader parameter range +-
}
