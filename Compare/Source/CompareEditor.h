#pragma once
#include "CompareProcessor.h"
#include "gui/PeqLookAndFeel.h"

namespace compare::ui {
// Waveform of the selected reference with playhead and loops; Free: click = jump, drag = new loop (beat-snapped),
// click inside a loop = activate / deactivate, drag a loop edge = adjust, x = delete. Accepts dropped audio files.
class WaveTransport : public juce::Component, public juce::FileDragAndDropTarget {
public:
    explicit WaveTransport(CompareProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray& files, int, int) override { proc.addFiles(files); }
    void fileDragEnter(const juce::StringArray&, int, int) override { dragOver = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dragOver = false; repaint(); }
    std::function<void()> onAddClicked;
private:
    int sel() const; float xFor(int64_t s) const; int64_t posFor(float x) const;
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(6, 6).withTrimmedBottom(26); }
    CompareProcessor& proc; bool dragOver = false;
    enum class Drag { None, NewLoop, LoopStart, LoopEnd } drag = Drag::None;
    int dragLoop = -1; int64_t dragFrom = 0, dragTo = 0; juce::Point<float> downPos;
};

// analysis display: level line, stereo width, punch dots; click = solo band; Ctrl-click = freeze level line.
class AnalysisView : public juce::Component {
public:
    explicit AnalysisView(CompareProcessor& p) : proc(p) {}
    void paint(juce::Graphics&) override;
    void mouseMove(const juce::MouseEvent& e) override { hover = e.position; repaint(); }
    void mouseExit(const juce::MouseEvent&) override { hover = { -1, -1 }; repaint(); }
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override { dragEdge = 0; }
    void update();                        // pull a new analysis snapshot (timer)
    float scaleDb() const;
private:
    juce::Rectangle<float> plot() const { return getLocalBounds().toFloat().reduced(34, 8).withTrimmedBottom(16); }
    float xFor(double f) const; double fFor(float x) const; float yFor(double db) const;
    CompareProcessor& proc;
    CompareProcessor::Analysis data; bool frozen = false; std::array<double, kLineBands> frozenLine{};
    juce::Point<float> hover { -1, -1 }; int dragEdge = 0;
};
} // namespace compare::ui

class CompareEditor : public juce::AudioProcessorEditor, private juce::Timer, private juce::ChangeListener {
public:
    explicit CompareEditor(CompareProcessor&);
    ~CompareEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
private:
    void timerCallback() override;
    void changeListenerCallback(juce::ChangeBroadcaster*) override { rebuildTabs(); repaint(); }
    void rebuildTabs();
    void addFiles();
    void showLevelMatchMenu(); void showAlignMenu(); void showSettings();
    void setP(const juce::String& id, float v);
    float getP(const juce::String& id) const;
    void setCompact(bool c);
    CompareProcessor& proc;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    compare::ui::WaveTransport wave; compare::ui::AnalysisView analysis;
    juce::TextButton mirrorB { "MIRROR" }, freeB { "FREE" }, alignB { "TRACK ALIGN" }, matchB { "LEVEL MATCH" }, addB { "+ ADD REFERENCE TRACKS" },
        origB { "ORIGINAL" }, refB { "REFERENCE" }, resetB { "RESET" }, compactB { "COMPACT" }, mixB { "MIX" },
        peakModeB { "PEAK" }, loudModeB { "INTEGRATED LUFS" };
    peq::ui::IconButton settingsB { "Settings", peq::ui::Icon::Gear };
    peq::ui::ValueSlider gain { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    juce::Slider manualAlign { juce::Slider::LinearHorizontal, juce::Slider::TextBoxRight };
    struct Tab { std::unique_ptr<juce::TextButton> b, x; int slot; };
    std::vector<Tab> tabs;
    std::unique_ptr<juce::FileChooser> chooser;
    bool compact = false, showManual = false;
    juce::Rectangle<int> meterL, meterR, tabArea, centre, header;
    float origPeakHold = -120, refPeakHold = -120;
};
