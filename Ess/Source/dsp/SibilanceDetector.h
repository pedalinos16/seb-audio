#pragma once
#include "dsp/FFT.h"
#include <complex>
#include <memory>
#include <vector>

namespace ess {

// Frame-based sibilance likelihood for solo vocals ("Single Vocal" mode).
// Every hop (2.5 ms) the last 20 ms of the full-band detection source are analysed:
//  f1  HF/LF ratio     : energy in the detection band vs. energy below 3 kHz
//  f2  noisiness       : spectral flatness of the power spectrum inside the detection band
//  f3  zero-crossing   : zero-crossing rate of the last 10 ms
//  f4  unvoicedness    : 1 - normalised autocorrelation peak for lags 2..12.5 ms (f0 80..500 Hz)
// likelihood = clamp( sqrt(f2 * f4) * (0.5 + 0.25 f1 + 0.25 f3) ), then attack/release smoothed.
// Bright but voiced/tonal content has low flatness and high periodicity -> low likelihood.
class SibilanceDetector {
public:
    void prepare(double sampleRate);
    void reset() noexcept;
    void setBand(double hpHz, double lpHz) noexcept { bandLo = hpHz; bandHi = lpHz; }
    // push one sample; returns the smoothed likelihood (updated every hop)
    double push(double x) noexcept;
    double likelihood() const noexcept { return smooth; }
    double centroidHz() const noexcept { return centroid; }   // spectral centroid 2-16 kHz of the last frame (S high, SH low)
    int analysisDelay() const noexcept { return delay; } // samples the audio/level path should be delayed to align
    struct Features { double ratio = 0, flatness = 0, zcr = 0, periodicity = 0, raw = 0; };
    Features last;
    // learn: accumulate the power spectrum of frames with high sibilance likelihood
    bool learning = false; std::vector<double> learnAcc; long learnFrames = 0;
    double binHz() const noexcept { return fs / nfft; }
    int bins() const noexcept { return nfft / 2; }
private:
    void analyse() noexcept;
    double fs = 48000, bandLo = 6000, bandHi = 20000;
    int frame = 960, shortFrame = 480, hop = 120, nfft = 2048, delay = 288;
    std::vector<double> ring, win, winAc; int pos = 0, hopCount = 0;
    std::unique_ptr<peq::FFT> fft;
    std::vector<std::complex<double>> spec;
    double raw = 0, smooth = 0, attC = 0, relC = 0, centroid = 6000;
};

} // namespace ess
