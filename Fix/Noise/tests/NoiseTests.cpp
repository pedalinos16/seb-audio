#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <cstdio>
#include "NoiseEngine.h"
#include "TestSignals.h"
using namespace fixnoise;
using namespace fixtest;

namespace {
constexpr double fs = 48000;
Vec run(NoiseEngine& e, const Vec& x) {   // latency-compensated
    const size_t L = size_t(e.latencySamples()); Vec buf(x); buf.resize(x.size() + L, 0.0);
    for (size_t s = 0; s < buf.size(); s += 512) { double* ch[1] = { buf.data() + s }; e.process(ch, 1, int(std::min<size_t>(512, buf.size() - s))); }
    return Vec(buf.begin() + long(L), buf.begin() + long(L + x.size()));
}
// noise types: 0 white, 1 pink, 2 fan (low-passed rumble + a whine at 1.2 kHz and its harmonic)
Vec noise(int type, size_t n, unsigned seed) {
    std::mt19937 rng(seed); std::normal_distribution<double> G(0, 1); Vec v(n); double b[7] {}, lp = 0;
    for (size_t i = 0; i < n; ++i) {
        const double w = G(rng);
        if (type == 0) v[i] = w;
        else if (type == 1) {   // Paul Kellet's pink filter
            b[0] = 0.99886 * b[0] + w * 0.0555179; b[1] = 0.99332 * b[1] + w * 0.0750759; b[2] = 0.96900 * b[2] + w * 0.1538520; b[3] = 0.86650 * b[3] + w * 0.3104856;
            b[4] = 0.55000 * b[4] + w * 0.5329522; b[5] = -0.7616 * b[5] - w * 0.0168980; v[i] = b[0] + b[1] + b[2] + b[3] + b[4] + b[5] + b[6] + w * 0.5362; b[6] = w * 0.115926;
        } else { lp += 0.05 * (w - lp); const double t = i / fs; v[i] = 3 * lp + 0.25 * std::sin(2 * kPi * 1200 * t) + 0.12 * std::sin(2 * kPi * 2400 * t + 1); }
    }
    return v;
}
Vec speech(double sec) { auto v = voice(fs, sec, 3); double pk = 1e-12; for (auto q : v) pk = std::max(pk, std::abs(q)); for (auto& q : v) q *= 0.5 / pk; return v; }
Vec scaled(const Vec& v, double rmsDb) { double e = 0; for (auto q : v) e += q * q; const double g = std::pow(10.0, rmsDb / 20) / std::sqrt(e / v.size()); Vec o(v); for (auto& q : o) q *= g; return o; }
double rmsDb(const Vec& v, size_t a, size_t b) { return 10 * std::log10(energy(v, a, b) / double(b - a) + 1e-30); }
}

TEST_CASE("N1: SI-SDR improves on speech in white / pink / fan noise at 0-20 dB SNR", "[noise]") {
    const double sec = 12; const auto s = speech(sec); const double sDb = rmsDb(s, 0, s.size());
    const char* names[3] = { "white", "pink", "fan + whine" }; const double needs[3][3] = { { 6, 4.5, 3 }, { 6, 4.5, 3 }, { 5, 4, 1.5 } };   // at 0 / 10 / 20 dB SNR
    // (fan: the cap on the adaptive estimate that protects sustained music costs low-frequency reduction - see behavior_targets N1)
    for (int type = 0; type < 3; ++type)
        for (int k = 0; k < 3; ++k) {
            const double snr = 10.0 * k; const auto nz = scaled(noise(type, s.size(), 7 + type), sDb - snr);
            Vec x(s); for (size_t i = 0; i < x.size(); ++i) x[i] += nz[i];
            NoiseEngine e; e.prepare(fs, 512, 1); e.setParams(Params {}); e.reset();
            const auto y = run(e, x); const size_t a = size_t(3 * fs), b = x.size();
            const double s0 = siSdr(x, s, a, b), s1 = siSdr(y, s, a, b);
            std::printf("N1 %-12s SNR %2.0f dB: SI-SDR %5.1f -> %5.1f dB (%+.1f, need %+.1f)\n", names[type], snr, s0, s1, s1 - s0, needs[type][k]);
            CHECK(s1 - s0 >= needs[type][k]);
        }
}

TEST_CASE("N2: residual noise ~ the set reduction; N3: musical noise (kurtosis ratio)", "[noise]") {
    for (int type = 0; type < 3; ++type)
        for (double red : { 6.0, 12.0, 20.0 }) {
            const auto nz = scaled(noise(type, size_t(10 * fs), 11 + type), -30);
            NoiseEngine e; e.prepare(fs, 512, 1); Params p; p.reductionDb = red; p.tonalReductionDb = red; e.setParams(p); e.reset();
            const auto y = run(e, nz); const size_t a = size_t(3 * fs), b = nz.size();
            const double got = rmsDb(y, a, b) - rmsDb(nz, a, b);
            // kurtosis of the power spectrum values (STFT 512, Hann) of the output vs. the input noise
            auto kurt = [&](const Vec& v) {
                const int M = 512; peq::FFT f(9); std::vector<std::complex<double>> buf(M); double m1 = 0, m2 = 0, m4 = 0; long n = 0;
                for (size_t s0 = a; s0 + M <= b; s0 += M / 2) {
                    for (int i = 0; i < M; ++i) buf[size_t(i)] = v[s0 + size_t(i)] * (0.5 - 0.5 * std::cos(2 * kPi * (i + 0.5) / M));
                    f.forward(buf.data());
                    for (int k = 8; k < M / 2; ++k) { const double pw = std::norm(buf[size_t(k)]); m1 += pw; m2 += pw * pw; m4 += pw * pw * pw * pw; ++n; }
                }
                m1 /= n; m2 /= n; m4 /= n; return m4 / (m2 * m2);
            };
            const double kr = kurt(y) / kurt(nz);
            std::printf("N2/N3 %d, reduction %2.0f dB: residual %+.1f dB, kurtosis ratio %.2f\n", type, red, got, kr);
            CHECK(std::abs(got + red) <= 3.0); CHECK(kr <= 1.5);
        }
}

TEST_CASE("N4: latency exact, delta, learn, tonal handling, CPU", "[noise]") {
    NoiseEngine e; e.prepare(fs, 512, 1); Params p; p.reductionDb = 0; p.tonalReductionDb = 0; e.setParams(p); e.reset();
    Vec imp(size_t(e.latencySamples() + 4096), 0.0); imp[300] = 1.0; Vec y(imp);
    for (size_t s = 0; s < y.size(); s += 512) { double* ch[1] = { y.data() + s }; e.process(ch, 1, int(std::min<size_t>(512, y.size() - s))); }
    size_t pk = 0; for (size_t i = 0; i < y.size(); ++i) if (std::abs(y[i]) > std::abs(y[pk])) pk = i;
    std::printf("N4: latency %d samples, impulse at %zu (expected %d), value %.6f\n", e.latencySamples(), pk, 300 + e.latencySamples(), y[pk]);
    CHECK(int(pk) == 300 + e.latencySamples()); CHECK(std::abs(y[pk] - 1.0) < 1e-6);
    // delta + output = delayed input
    const auto s = speech(6); const auto nz = scaled(noise(1, s.size(), 3), rmsDb(s, 0, s.size()) - 10); Vec x(s); for (size_t i = 0; i < x.size(); ++i) x[i] += nz[i];
    NoiseEngine d; d.prepare(fs, 512, 1); Params pd; pd.deltaOnly = true; d.setParams(pd); d.reset(); const auto yd = run(d, x);
    NoiseEngine o; o.prepare(fs, 512, 1); o.setParams(Params {}); o.reset(); const auto yo = run(o, x);
    double err = 0; for (size_t i = 0; i < x.size(); ++i) err += std::pow(yd[i] + yo[i] - x[i], 2); CHECK(err < 1e-18);
    // learn: a profile learned from noise alone, then used
    NoiseEngine l; l.prepare(fs, 512, 1); Params pl; pl.mode = Mode::Learned; pl.learn = true; l.setParams(pl); l.reset();
    const auto nOnly = scaled(noise(0, size_t(3 * fs), 5), -30); run(l, nOnly); pl.learn = false; l.setParams(pl);
    const auto yl = run(l, nOnly);
    std::printf("N4: profile learned %d, residual with the learned profile %+.1f dB (reduction 12 dB)\n", int(l.hasProfile()), rmsDb(yl, size_t(fs), yl.size()) - rmsDb(nOnly, size_t(fs), nOnly.size()));
    CHECK(l.hasProfile()); CHECK(l.learnedProfile().size() == size_t(l.fftSize() / 2 + 1));
    // tonal handling: the whine of the fan is reduced by the tonal reduction, independent of the noisy part
    const auto fan = scaled(noise(2, size_t(8 * fs), 9), -30);
    double whine[2] {};
    for (int k = 0; k < 2; ++k) {
        NoiseEngine t; t.prepare(fs, 512, 1); Params pt; pt.reductionDb = 6; pt.tonalReductionDb = k == 0 ? 6 : 24; t.setParams(pt); t.reset(); const auto yt = run(t, fan);
        double c = 0, sn = 0; for (size_t i = size_t(3 * fs); i < yt.size(); ++i) { c += yt[i] * std::cos(2 * kPi * 1200 * i / fs); sn += yt[i] * std::sin(2 * kPi * 1200 * i / fs); }
        whine[k] = 10 * std::log10(c * c + sn * sn);
    }
    std::printf("N4: whine at 1.2 kHz with tonal reduction 24 vs 6 dB: %.1f dB lower\n", whine[0] - whine[1]);
    CHECK(whine[0] - whine[1] > 12.0);
    // CPU stereo
    NoiseEngine c2; c2.prepare(fs, 512, 2); c2.setParams(Params {}); c2.reset(); Vec A(x), B(x);
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t k = 0; k + 512 <= A.size(); k += 512) { double* ch[2] = { A.data() + k, B.data() + k }; c2.process(ch, 2, 512); }
    const double cpu = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / 6.0;
    std::printf("N4: CPU stereo %.1f %% of one core\n", 100 * cpu); CHECK(cpu < 0.1);
}
