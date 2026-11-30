// Render interleaved stereo float32 raw audio through the Press engine (latency removed); writes the gain-change trace
// (dB, one value per 10 ms). WAV I/O is done by tools/compare_comp.py (--render ...).
// usage: press_render in.f32 out.f32 gr.f32 --fs 48000 [--style Clean] [--threshold -20] [--ratio 4] [--knee 6] [--range 60]
//        [--attack 10] [--release 150] [--auto-release] [--hold 0] [--lookahead 0] [--makeup 0] [--mix 100]
//        [--character off|tube|diode|bright] [--drive 6] [--post] [--os 0..5] [--link 100] [--stereo 0..5]
#include "dsp/PressEngine.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: press_render in.f32 out.f32 gr.f32 [options]\n"); return 2; }
    press::PressParams p; double fs = 48000;
    for (int i = 4; i < argc; ++i) {
        const std::string a = argv[i]; auto v = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        auto d = [&]() { return std::atof(v().c_str()); };
        if (a == "--fs") fs = d();
        else if (a == "--style") { const auto s = v(); for (int k = 0; k < press::kNumStyles; ++k) if (s == press::kStyles[k].name) p.style = k; }
        else if (a == "--threshold") p.thresholdDb = d(); else if (a == "--ratio") p.ratio = d(); else if (a == "--knee") p.kneeDb = d();
        else if (a == "--range") p.rangeDb = d(); else if (a == "--attack") p.attackMs = d(); else if (a == "--release") p.releaseMs = d();
        else if (a == "--auto-release") p.autoRelease = true; else if (a == "--hold") p.holdMs = d();
        else if (a == "--lookahead") { p.lookaheadMs = d(); p.lookaheadMaxMs = p.lookaheadMs; }
        else if (a == "--makeup") p.makeupDb = d(); else if (a == "--mix") p.mix = d() / 100.0;
        else if (a == "--character") { const auto s = v(); p.character = s == "tube" ? press::Character::Tube : s == "diode" ? press::Character::Diode : s == "bright" ? press::Character::Bright : press::Character::Off; }
        else if (a == "--drive") p.driveDb = d(); else if (a == "--post") p.charPost = true;
        else if (a == "--os") p.oversamplingLog2 = std::atoi(v().c_str()); else if (a == "--link") p.link = d() / 100.0;
        else if (a == "--stereo") p.stereo = press::StereoMode(std::atoi(v().c_str()));
    }
    FILE* f = std::fopen(argv[1], "rb"); if (!f) { std::perror(argv[1]); return 1; }
    std::vector<float> x; float buf[4096]; size_t r;
    while ((r = std::fread(buf, 4, 4096, f)) > 0) x.insert(x.end(), buf, buf + r);
    std::fclose(f);
    const size_t n = x.size() / 2;
    press::PressEngine e; e.prepare(fs, 512, 2); e.setParams(p);
    const int lat = e.latencySamples();
    std::vector<float> L(n + size_t(lat), 0.0f), R(n + size_t(lat), 0.0f);
    for (size_t i = 0; i < n; ++i) { L[i] = x[2 * i]; R[i] = x[2 * i + 1]; }
    std::vector<float> grs; int read = 0;
    for (size_t s = 0; s < L.size(); s += 480) {
        const int m = int(std::min<size_t>(480, L.size() - s));
        float* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, m);
        for (const int w = e.histWrite.load(); read < w; ++read) grs.push_back(e.hist[size_t(read % press::PressEngine::kHist)].gr);
    }
    std::vector<float> out(2 * n); for (size_t i = 0; i < n; ++i) { out[2 * i] = L[i + size_t(lat)]; out[2 * i + 1] = R[i + size_t(lat)]; }
    FILE* o = std::fopen(argv[2], "wb"); std::fwrite(out.data(), 4, out.size(), o); std::fclose(o);
    FILE* g = std::fopen(argv[3], "wb"); std::fwrite(grs.data(), 4, grs.size(), g); std::fclose(g);
    std::printf("style %s, latency %d samples, %zu frames\n", press::kStyles[p.style].name, lat, n);
}
