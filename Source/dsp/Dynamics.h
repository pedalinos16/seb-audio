#pragma once
#include "AnalogPrototype.h"
#include <cmath>

namespace peq {

// Per-band dynamics detector + gain computer (runs at the base sample rate).
//  * detector: band-pass (TPT SVF, unity peak gain) at the band's freq/Q
//  * level: blend of held peak (30 ms) and RMS (sqrt(2*mean square), 5 ms); a sine reads its peak in both
//  * ballistics: attack/release one-pole on the level, then dB
//  * gain computer: soft knee; offset = sign(range) * min(|range|, overshoot)
//    i.e. for a negative range the band level is held at the threshold until the range is used up.
//  * auto threshold: threshold = slow (3 s) average band level
class BandDetector {
public:
    void prepare(double sampleRate);
    void reset();
    // a/b: detector channels (b may be null -> mono). Returns the gain offset in dB at block end.
    double process(const double* a, const double* b, int n, double freq, double q, const DynParams& d) noexcept;
    double offsetDb() const noexcept { return offset; }
    bool isActive() const noexcept { return std::abs(offset) > 0.0 || running; }
    double levelDb() const noexcept { return lastLevelDb; }

    static double gainComputer(double levelDb, double thresholdDb, double kneeDb, double rangeDb) noexcept;

private:
    double fs = 48000.0;
    double i1[2]{}, i2[2]{};
    double ms = 0, pk = 0, env = 0, slowPow = 1e-6;
    double offset = 0, lastLevelDb = -120;
    bool running = false;
};

} // namespace peq
