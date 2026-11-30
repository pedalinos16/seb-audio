#pragma once
#include "dsp/AnalogPrototype.h"
#include <cstdlib>
#include <cstring>
#include <sstream>
#include <string>

// "bell,1000,6,1[,slope[,place]]"  types: bell lowshelf highshelf lowcut highcut notch bandpass tilt
inline bool parseBand(const std::string& s, peq::BandParams& p) {
    std::stringstream ss(s); std::string tok; int i = 0;
    while (std::getline(ss, tok, ',')) {
        switch (i++) {
        case 0: {
            const char* n[] = {"bell", "lowshelf", "highshelf", "lowcut", "highcut", "notch", "bandpass", "tilt"};
            bool ok = false;
            for (int k = 0; k < 8; ++k) if (tok == n[k]) { p.type = peq::BandType(k); ok = true; }
            if (!ok) return false; break;
        }
        case 1: p.freq = std::atof(tok.c_str()); break;
        case 2: p.gainDb = std::atof(tok.c_str()); break;
        case 3: p.q = std::atof(tok.c_str()); break;
        case 4: p.slopeDbPerOct = std::atoi(tok.c_str()); break;
        case 5: {
            const char* n[] = {"stereo", "left", "right", "mid", "side"};
            for (int k = 0; k < 5; ++k) if (tok == n[k]) p.placement = peq::StereoPlacement(k);
            break;
        }
        default: return false;
        }
    }
    return i >= 2;
}
