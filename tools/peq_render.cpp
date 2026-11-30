// Renders PEQ's impulse response for given band settings to a 32-bit float WAV.
// usage: peq_render --fs 48000 --len 65536 --band bell,1000,6,1 [--band ...] [--gain dB] [--mode zero|natural|linear]
//                   [--res 0..4] [--keep-latency] [--analog] -o ir.wav
//   By default the reported latency is removed from the rendered IR (so it lines up with a reference).
//   --analog : write the ideal analog-prototype IR instead (frequency sampling, for reference checks)
#include "BandArgs.h"
#include "dsp/EqEngine.h"
#include "dsp/FFT.h"
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdint>
#include <numbers>
#include <chrono>
#include <thread>
#include <vector>

static void writeWav(const char* path, const std::vector<float>& x, int fs) {
    FILE* f = std::fopen(path, "wb"); if (!f) { std::perror(path); std::exit(1); }
    auto u32 = [&](uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { std::fwrite(&v, 2, 1, f); };
    const uint32_t bytes = uint32_t(x.size() * 4);
    std::fwrite("RIFF", 1, 4, f); u32(36 + bytes); std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16); u16(3); u16(1); u32(uint32_t(fs)); u32(uint32_t(fs) * 4); u16(4); u16(32);
    std::fwrite("data", 1, 4, f); u32(bytes); std::fwrite(x.data(), 4, x.size(), f); std::fclose(f);
}

int main(int argc, char** argv) {
    double fs = 48000; int len = 65536; double outDb = 0; bool analog = false, keepLatency = false; const char* out = "ir.wav";
    peq::PhaseMode mode = peq::PhaseMode::ZeroLatency; int res = 2;
    std::vector<peq::BandParams> bands;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto next = [&]() { if (i + 1 >= argc) { std::fprintf(stderr, "missing value for %s\n", a.c_str()); std::exit(2); } return std::string(argv[++i]); };
        if (a == "--fs") fs = std::atof(next().c_str());
        else if (a == "--len") len = std::atoi(next().c_str());
        else if (a == "--gain") outDb = std::atof(next().c_str());
        else if (a == "--analog") analog = true;
        else if (a == "--keep-latency") keepLatency = true;
        else if (a == "--res") res = std::atoi(next().c_str());
        else if (a == "--mode") { const auto m = next(); mode = m == "natural" ? peq::PhaseMode::Natural : m == "linear" ? peq::PhaseMode::Linear : peq::PhaseMode::ZeroLatency; }
        else if (a == "-o") { static std::string o; o = next(); out = o.c_str(); }
        else if (a == "--band") { peq::BandParams p; if (!parseBand(next(), p)) { std::fprintf(stderr, "bad band\n"); return 2; } bands.push_back(p); }
        else { std::fprintf(stderr, "unknown arg %s\n", a.c_str()); return 2; }
    }
    if ((int)bands.size() > peq::kMaxBands) { std::fprintf(stderr, "too many bands\n"); return 2; }
    std::vector<float> out_(static_cast<size_t>(len));
    if (analog) {
        // inverse DFT of the analog response sampled on the FFT grid (real, length len)
        const double g = std::pow(10.0, outDb / 20.0);
        std::vector<std::complex<double>> H(len / 2 + 1);
        for (int k = 0; k <= len / 2; ++k) {
            std::complex<double> h = g; const double f = std::max(k * fs / len, 1e-3);
            for (auto& b : bands) h *= peq::evalBandAnalog(b, f);
            // the analog prototype is not band-limited: fade it to a flat response above ~0.45 fs so the
            // sampled spectrum has no discontinuity at Nyquist (otherwise the IR time-aliases)
            const double fa = std::min(20000.0, 0.45 * fs), fb = 0.5 * fs;
            if (f > fa) { const double w = 0.5 + 0.5 * std::cos(std::numbers::pi * std::min(1.0, (f - fa) / (fb - fa))); h = w * h + (1 - w) * std::abs(h); }
            H[k] = h;
        }
        // inverse real FFT (len must be a power of two)
        int order = 0; while ((1 << order) < len) ++order;
        if ((1 << order) != len) { std::fprintf(stderr, "--analog needs a power-of-two --len\n"); return 2; }
        peq::FFT fft(order);
        std::vector<std::complex<double>> full(static_cast<size_t>(len));
        for (int k = 0; k <= len / 2; ++k) { full[size_t(k)] = H[size_t(k)]; if (k > 0 && k < len / 2) full[size_t(len - k)] = std::conj(H[size_t(k)]); }
        full[size_t(len / 2)] = std::complex<double>(full[size_t(len / 2)].real(), 0.0);
        fft.inverse(full.data());
        for (int n = 0; n < len; ++n) out_[size_t(n)] = float(full[size_t(n)].real());
    } else {
        peq::EqEngine e; e.prepare(fs, 512, 1); e.setPhaseMode(mode, res);
        for (int i = 0; i < peq::kMaxBands; ++i) e.setBand(i, i < (int)bands.size() ? bands[size_t(i)] : peq::BandParams::off());
        e.setOutputGainDb(outDb);
        std::vector<double> warm(4096, 0.0);
        for (int k = 0; k < 40; ++k) { double* w[1] = {warm.data()}; e.process(w, 1, 4096); }
        if (mode != peq::PhaseMode::ZeroLatency) {
            for (int t = 0; t < 4000 && e.kernelCount() < 1; ++t) std::this_thread::sleep_for(std::chrono::milliseconds(5));
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            for (int k = 0; k < 40; ++k) { double* w[1] = {warm.data()}; e.process(w, 1, 4096); }
        }
        e.reset();
        const int lat = keepLatency ? 0 : e.latencySamples();
        std::vector<double> x(size_t(len), 0.0); x[0] = 1.0;
        for (int s = 0; s < len; s += 512) { double* q[1] = {x.data() + s}; e.process(q, 1, std::min(512, len - s)); }
        // remove the latency by a circular shift: linear-phase pre-ringing (before the main peak) wraps to the
        // end of the buffer, i.e. "negative time", which is exactly what an FFT-based comparison expects
        for (int n = 0; n < len; ++n) out_[size_t(n)] = float(x[size_t((n + lat) % len)]);
        std::printf("mode %d, reported latency %d samples%s\n", int(mode), e.latencySamples(), keepLatency ? " (kept)" : " (removed)");
    }
    writeWav(out, out_, int(fs));
    std::printf("wrote %s (%d samples @ %g Hz, %zu bands%s)\n", out, len, fs, bands.size(), analog ? ", analog reference" : "");
}
