// Render interleaved stereo float32 raw audio through the Ceiling engine (latency removed) and write the gain-reduction
// trace (dB, one value per 10 ms). WAV I/O is done by the Python tools (compare_limiter.py --render ...).
// usage: ceiling_render in.f32 out.f32 gr.f32 --fs 48000 [--style Modern] [--gain 6] [--ceiling -1] [--lookahead 1]
//        [--attack 10] [--release 100] [--link-t 75] [--link-r 100] [--tp] [--os 0..5] [--dc]
#include "dsp/CeilingEngine.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: ceiling_render in.f32 out.f32 gr.f32 [options]\n"); return 2; }
    ceiling::CeilingParams p; double fs = 48000;
    for (int i = 4; i < argc; ++i) {
        const std::string a = argv[i]; auto v = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--fs") fs = std::atof(v().c_str());
        else if (a == "--style") { const auto s = v(); for (int k = 0; k < ceiling::kNumStyles; ++k) if (s == ceiling::kStyles[k].name) p.style = k; }
        else if (a == "--gain") p.gainDb = std::atof(v().c_str());
        else if (a == "--ceiling") p.ceilingDb = std::atof(v().c_str());
        else if (a == "--lookahead") p.lookaheadMs = std::atof(v().c_str());
        else if (a == "--attack") p.attackMs = std::atof(v().c_str());
        else if (a == "--release") p.releaseMs = std::atof(v().c_str());
        else if (a == "--link-t") p.linkTransient = std::atof(v().c_str()) / 100.0;
        else if (a == "--link-r") p.linkRelease = std::atof(v().c_str()) / 100.0;
        else if (a == "--tp") p.truePeak = true;
        else if (a == "--os") p.oversamplingLog2 = std::atoi(v().c_str());
        else if (a == "--dc") p.dcFilter = true;
    }
    FILE* f = std::fopen(argv[1], "rb"); if (!f) { std::perror(argv[1]); return 1; }
    std::vector<float> x; float buf[4096]; size_t r;
    while ((r = std::fread(buf, 4, 4096, f)) > 0) x.insert(x.end(), buf, buf + r);
    std::fclose(f);
    const size_t n = x.size() / 2;
    ceiling::CeilingEngine e; e.prepare(fs, 512, 2); e.setParams(p);
    const int lat = e.latencySamples();
    std::vector<float> L(n + size_t(lat), 0.0f), R(n + size_t(lat), 0.0f);
    for (size_t i = 0; i < n; ++i) { L[i] = x[2 * i]; R[i] = x[2 * i + 1]; }
    std::vector<float> grs; int read = 0;
    for (size_t s = 0; s < L.size(); s += 512) {
        const int m = int(std::min<size_t>(512, L.size() - s));
        float* ch[2] = {L.data() + s, R.data() + s}; e.process(ch, 2, m);
        const int w = e.histWrite.load();
        for (; read < w; ++read) grs.push_back(-e.hist[size_t(read % ceiling::CeilingEngine::kHist)].gr);
    }
    std::vector<float> out(2 * n); for (size_t i = 0; i < n; ++i) { out[2 * i] = L[i + size_t(lat)]; out[2 * i + 1] = R[i + size_t(lat)]; }
    FILE* o = std::fopen(argv[2], "wb"); std::fwrite(out.data(), 4, out.size(), o); std::fclose(o);
    // the GR trace is aligned with the output: drop the frames that cover the latency
    const size_t skip = size_t(lat / (fs / 100.0));
    FILE* g = std::fopen(argv[3], "wb"); if (grs.size() > skip) std::fwrite(grs.data() + skip, 4, grs.size() - skip, g); std::fclose(g);
    std::printf("style %s, latency %d samples (%.2f ms), %zu frames\n", ceiling::kStyles[p.style].name, lat, 1000.0 * lat / fs, n);
}
