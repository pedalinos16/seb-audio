#pragma once
namespace rider {
enum class AutoMode { Off = 0, Write, Read };
struct RiderParams {
    double targetDb = -21, vocalSensDb = 0, musicSensDb = 0, rangeMinDb = -6, rangeMaxDb = 6;
    bool fast = false;
    AutoMode mode = AutoMode::Off;
    double faderDb = 0;          // Read mode: the gain to apply (host automation); touch: manual gain
    bool touch = false;          // GUI fader held: manual override
    bool useMusic = true;        // music side chain active when connected
    double lookaheadMs = 0, outDb = 0;
    bool bypass = false;
};
}
