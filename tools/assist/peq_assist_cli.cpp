// peq_assist_cli: runs the PEQ Mixing Assist analysis on a raw mono float32 file and prints the proposals as JSON.
//   peq_assist_cli <file.f32> <sampleRate> <sourceIndex>      (source index = assist::SourceType, 0 = Lead Vocal male)
//   peq_assist_cli --ltas <file.f32> <sampleRate>             gated long-term spectrum per 1/24-octave band (dB, pink = flat)
//   peq_assist_cli --dyn <file.f32> <sampleRate> <plugin> <source>   dynamics assists: plugin 0 Press, 1 Ceiling, 2 Bands
// Used by tools/assist/eval_real.py (validation on CC BY recordings; audio is fetched by script, never committed).
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
#include "assist/MixAssist.h"
#include "assist/DynAssist.h"

int main(int argc, char** argv) {
    const bool ltas = argc >= 2 && std::string(argv[1]) == "--ltas";
    const bool dyn = argc >= 2 && std::string(argv[1]) == "--dyn";
    if (dyn) {   // mono file, one channel: the proposals of the dynamics assists as JSON (tools/assist/eval_dyn.py)
        if (argc < 6) { std::fprintf(stderr, "usage: %s --dyn file.f32 rate plugin source\n", argv[0]); return 2; }
        std::FILE* f = std::fopen(argv[2], "rb");
        if (!f) { std::perror(argv[2]); return 1; }
        std::vector<float> x; float buf[4096]; size_t n;
        while ((n = std::fread(buf, sizeof(float), 4096, f)) > 0) x.insert(x.end(), buf, buf + n);
        std::fclose(f);
        std::vector<float> il(x.size() * 2); for (size_t i = 0; i < x.size(); ++i) { il[2 * i] = x[i]; il[2 * i + 1] = 0.0f; }
        peq::assist::DynLearner l; l.prepare(std::atof(argv[3]), 1);
        l.pushStereo(il.data(), int(x.size()));
        const auto plug = peq::assist::DynPlugin(std::atoi(argv[4])); const int src = std::atoi(argv[5]);
        const auto st = l.stats(); const auto s = l.analyse(plug, src);
        std::printf("{\"activeSeconds\": %.2f, \"rmsP10\": %.2f, \"rmsP50\": %.2f, \"rmsP90\": %.2f, \"rmsP99\": %.2f, \"peakDb\": %.2f, \"truePeakDb\": %.2f, "
                    "\"crestDb\": %.2f, \"transientsPerSecond\": %.2f, \"integratedLufs\": %.2f, \"loudnessRange\": %.2f, \"proposals\": [",
                    st.activeSeconds, st.rmsP10, st.rmsP50, st.rmsP90, st.rmsP99, st.peakDb, st.truePeakDb, st.crestDb, st.transientsPerSecond, st.integratedLufs, st.loudnessRange);
        for (size_t i = 0; i < s.size(); ++i) {
            std::printf("%s{\"title\": \"%s\", \"changes\": {", i ? ", " : "", s[i].title.c_str());
            for (size_t k = 0; k < s[i].changes.size(); ++k) std::printf("%s\"%s\": %.3f", k ? ", " : "", s[i].changes[k].id.c_str(), s[i].changes[k].value);
            std::printf("}}");
        }
        std::printf("]}\n");
        return 0;
    }
    if (ltas) { ++argv; --argc; }
    if (argc < (ltas ? 3 : 4)) { std::fprintf(stderr, "usage: %s file.f32 rate source | --ltas file.f32 rate\n", argv[0]); return 2; }
    std::FILE* f = std::fopen(argv[1], "rb");
    if (!f) { std::perror(argv[1]); return 1; }
    std::vector<float> x; float buf[4096]; size_t n;
    while ((n = std::fread(buf, sizeof(float), 4096, f)) > 0) x.insert(x.end(), buf, buf + n);
    std::fclose(f);
    peq::assist::Learner l; l.prepare(std::atof(argv[2]));
    l.push(x.data(), int(x.size()));
    if (ltas) {   // used by tools/assist/vocal_profiles.py (profile derivation)
        const auto L = l.ltasDb();
        std::printf("{\"activeSeconds\": %.2f, \"lowF0\": %.1f, \"medianF0\": %.1f, \"centres\": [", l.activeSeconds(), l.lowF0(), l.medianF0());
        for (int b = 0; b < l.numBands(); ++b) std::printf("%s%.3f", b ? ", " : "", l.bandCentre(b));
        std::printf("], \"ltasDb\": [");
        for (size_t b = 0; b < L.size(); ++b) std::printf("%s%.3f", b ? ", " : "", L[b]);
        std::printf("]}\n");
        return 0;
    }
    const auto s = l.analyse(peq::assist::SourceType(std::atoi(argv[3])));
    std::printf("{\"activeSeconds\": %.2f, \"mismatchDb\": %.2f, \"lowF0\": %.1f, \"proposals\": [", l.activeSeconds(), l.lastMismatchDb(), l.lowF0());
    for (size_t i = 0; i < s.size(); ++i) {
        std::string r; for (char c : s[i].reason) { if (c == '"' || c == '\\') r += '\\'; r += c; }
        std::printf("%s{\"title\": \"%s\", \"kind\": %d, \"freq\": %.1f, \"gainDb\": %.2f, \"q\": %.2f, \"reason\": \"%s\"}",
                    i ? ", " : "", s[i].title.c_str(), int(s[i].kind), s[i].freq, s[i].gainDb, s[i].q, r.c_str());
    }
    std::printf("]}\n");
    return 0;
}
