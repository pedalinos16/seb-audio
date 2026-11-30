// Process a mono float32 raw file with the Ess engine; write the wet signal and the gain reduction
// trace (one value per 5 ms display frame). WAV I/O is done by the Python tools.
// usage: ess_render in.f32 out.f32 gr.f32 --fs 48000 [--mode allround|vocal] [--thr -30] [--range 12]
//        [--hp 6000] [--lp 20000] [--la 2] [--split] [--os 0|1|2] [--listen off|trigger|delta]
#include "dsp/EssEngine.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

int main(int argc, char** argv) {
    if (argc < 4) { std::fprintf(stderr, "usage: ess_render in.f32 out.f32 gr.f32 [options]\n"); return 2; }
    ess::EssParams p; double fs = 48000;
    for (int i = 4; i < argc; ++i) {
        const std::string a = argv[i]; auto v = [&]() { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
        if (a == "--fs") fs = std::atof(v().c_str());
        else if (a == "--mode") p.mode = v() == "allround" ? ess::DetectMode::Allround : ess::DetectMode::SingleVocal;
        else if (a == "--thr") p.thresholdDb = std::atof(v().c_str());
        else if (a == "--range") p.rangeDb = std::atof(v().c_str());
        else if (a == "--hp") p.hpHz = std::atof(v().c_str());
        else if (a == "--lp") p.lpHz = std::atof(v().c_str());
        else if (a == "--la") p.lookaheadMs = std::atof(v().c_str());
        else if (a == "--split") p.processing = ess::Processing::Split;
        else if (a == "--os") p.oversampling = std::atoi(v().c_str());
        else if (a == "--listen") { const auto l = v(); p.listen = l == "trigger" ? ess::Listen::Trigger : l == "delta" ? ess::Listen::Delta : ess::Listen::Off; }
    }
    FILE* f = std::fopen(argv[1], "rb"); if (!f) { std::perror(argv[1]); return 1; }
    std::vector<float> x; float buf[4096]; size_t r;
    while ((r = std::fread(buf, 4, 4096, f)) > 0) x.insert(x.end(), buf, buf + r);
    std::fclose(f);
    ess::EssEngine e; e.prepare(fs, 512, 1); e.setParams(p);
    const int lat = e.latencySamples();
    std::vector<float> in(x); in.resize(x.size() + size_t(lat), 0.0f);
    std::vector<float> grs; ess::DisplayFrame fr;
    for (size_t s = 0; s < in.size(); s += 512) {
        const int m = int(std::min<size_t>(512, in.size() - s));
        float* ch[1] = {in.data() + s}; e.process(ch, 1, m);
        while (e.display.pop(fr)) grs.push_back(fr.grDb);
    }
    FILE* o = std::fopen(argv[2], "wb"); std::fwrite(in.data() + lat, 4, x.size(), o); std::fclose(o);
    FILE* g = std::fopen(argv[3], "wb"); std::fwrite(grs.data(), 4, grs.size(), g); std::fclose(g);
    std::printf("latency %d samples (%.2f ms); %zu samples; %zu GR frames\n", lat, 1000.0 * lat / fs, x.size(), grs.size());
}
