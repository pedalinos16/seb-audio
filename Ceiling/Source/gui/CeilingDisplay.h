#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

class CeilingProcessor;

namespace ceiling::ui {
// Scrolling level display: input (filled), output (filled, brighter), gain reduction (from the top), peak-GR labels.
class LevelDisplay : public juce::Component {
public:
    explicit LevelDisplay(CeilingProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    void pull();                                    // read new history points from the engine (GUI thread)
    int mode = 1;                                   // 0 fast (3 s), 1 slow (8 s), 2 very slow (20 s), 3 off
    static constexpr float kRange = 36.0f;          // dB shown below 0 dBFS
private:
    struct P { float in, out, gr; };
    CeilingProcessor& proc;
    std::vector<P> pts = std::vector<P>(4000, P { -120, -120, 0 });
    int head = 0, lastRead = 0;
};

// Vertical loudness bar with scale options (absolute, EBU +9 / +18 around -23 LUFS, K-12 / K-14 / K-20).
struct LoudnessScale { const char* name; float ref, lo, hi; };
inline constexpr LoudnessScale kScales[] = { { "LUFS", 0, -48, 0 }, { "EBU +9", -23, -18, 9 }, { "EBU +18", -23, -36, 18 },
                                             { "K-12", -12, -24, 12 }, { "K-14", -14, -26, 14 }, { "K-20", -20, -32, 20 } };
} // namespace ceiling::ui
