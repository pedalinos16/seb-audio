#pragma once
#include <array>
#include "dsp/AnalogPrototype.h"

namespace press {
enum class StereoMode { Stereo = 0, MidSide, MidOnly, SideOnly, MidToSide, SideToMid };
enum class Character { Off = 0, Tube, Diode, Bright };
// side-chain EQ shapes: PEQ's 8 plus brickwall low/high cut and all-pass
enum class ScType { Bell = 0, LowShelf, HighShelf, LowCut, HighCut, Notch, BandPass, TiltShelf, BrickLow, BrickHigh, AllPass };
inline constexpr int kScBands = 6;

struct ScBand {
    bool enabled = false; ScType type = ScType::Bell; double freq = 1000, gainDb = 0, q = 1; int slope = 12;
    peq::StereoPlacement placement = peq::StereoPlacement::Stereo;   // Stereo, Mid or Side
};

struct PressParams {
    double thresholdDb = -18, ratio = 4, kneeDb = 6, rangeDb = 60;
    double attackMs = 10, releaseMs = 150, holdMs = 0, lookaheadMs = 0, lookaheadMaxMs = 0;   // max defines the latency
    bool autoRelease = false;
    double makeupDb = 0; bool autoGain = false;
    double mix = 1.0;                  // dry/wet 0..1
    double outDb = 0;
    int style = 0;                     // index into kStyles (Clean)
    Character character = Character::Off; double driveDb = 0; bool charPost = false;
    double link = 1.0; StereoMode stereo = StereoMode::Stereo;
    bool sidechain = false, scListen = false;
    std::array<ScBand, kScBands> sc{};
    int oversamplingLog2 = 0;          // 0..5
    bool bypass = false;
};
} // namespace press
