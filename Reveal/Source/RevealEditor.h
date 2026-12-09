#pragma once
#include "RevealProcessor.h"
#include "gui/RevealGraph.h"
#include "gui/SessionViews.h"
#include "gui/CalibrationPanel.h"
#include "gui/PeqLookAndFeel.h"
#include <map>

namespace reveal::ui {
class Knob : public juce::Slider {
public:
    explicit Knob(bool small = false) : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow) {
        setTextBoxStyle(juce::Slider::TextBoxBelow, false, small ? 72 : 76, small ? 14 : 16);
        setColour(juce::Slider::textBoxTextColourId, peq::ui::colours::curve);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { showTextBox(); }
};
} // namespace reveal::ui

class RevealEditor : public juce::AudioProcessorEditor, private juce::Timer {
public:
    explicit RevealEditor(RevealProcessor&);
    ~RevealEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    // read-outs as shown (tests)
    juce::StringArray readoutLines() const;
private:
    void timerCallback() override;
    void setChoice(const juce::String& id, int v);
    void drawReadouts(juce::Graphics&, juce::Rectangle<int>);
    RevealProcessor& proc;
    int savedW, savedH; bool restoring = true;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    reveal::ui::RevealGraph graph;
    reveal::ui::RevealHeatmap heat;
    reveal::ui::GainView gainView;
    struct LabeledKnob { std::unique_ptr<reveal::ui::Knob> knob; std::unique_ptr<juce::Label> label; };
    std::map<juce::String, LabeledKnob> knobs;
    LabeledKnob& addKnob(const juce::String& id, const juce::String& name, juce::uint32 colour, bool small);
    void layoutKnob(LabeledKnob&, juce::Rectangle<int>);
    juce::ComboBox applyBox, engineBox, listenBox;
    juce::Label applyL, engineL, listenL, unmaskTitle;
    juce::Rectangle<int> unmaskPanel;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sAtt;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> cAtt;
    juce::TextButton cutB { "CUT MASKER" }, liftB { "LIFT TARGET" }, erbB { "ERB" }, barkB { "BARK" }, hzB { "HZ" },
        trackB { "TRACK" }, analyzerB { "ANALYZER" };
    juce::Label groupL, offsetL, sessionTitle;
    juce::TextEditor groupEdit, offsetEdit;
    juce::Rectangle<int> sessionArea, trackInfo;
    maskcore::MultiFrame lastMulti; bool haveMulti = false;
    // Phase E: session view
    juce::TextButton viewScB { "SIDE CHAIN" }, viewSessB { "SESSION" };
    juce::TextButton undoLowerB { "UNDO LOWER" };   // in the status line while LOWER (conflict list) has set this Reveal
    juce::ComboBox targetBox, maskerBox; juce::Label targetL, maskerL;
    reveal::ui::MatrixView matrix; reveal::ui::ConflictList conflicts;
    std::unique_ptr<maskcore::SessionFrame> lastSession; bool haveSession = false;
    std::vector<uint64_t> boxOwners; juce::StringArray boxNames;
    bool sessionView() const;
    void refreshSessionBoxes();
    juce::Rectangle<int> bottomArea;
    void drawSession(juce::Graphics&, juce::Rectangle<int>);
    void drawTrackRole(juce::Graphics&, juce::Rectangle<int>);
    void applyRoleVisibility();
    juce::Slider calKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow },
        calHpKnob { juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow };
    juce::TextButton monB { "MONITORS" }, hpB { "HEADPHONES" }, psyB { "PSYCHOACOUSTIC" }, lvlB { "LEVEL" }, calibrateB { "CALIBRATE..." };
    juce::ComboBox levelBox;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> calHpAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> levelAtt;
    void updateCalibrationPanel();
    reveal::ui::CalibrationPanel calPanel;
    juce::Label calTitle, calHelp, readTitle, analysisL, axisL, nameL;
    juce::TextEditor nameEdit;
    juce::ComboBox priorityBox;   // what this track is meant to be in the mix (uiState "priority")
    void updatePriorityBox();
    juce::ComboBox analysisBox;
    juce::Rectangle<int> header, status, side, readArea;
    maskcore::DisplayFrame last;
    bool haveLast = false;
    float lossAvg = 0, lossAvgSess = 0;   // target loss (%) averaged over ~2 s of target activity (read-outs)
    juce::Rectangle<int> banner;           // plain-language status line: what this instance does right now
    juce::String sideChainName() const;    // the track identified in this instance's side chain (Analyzer), or empty
    void drawBanner(juce::Graphics&, juce::Rectangle<int>);
    int idleTicks = 0;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> calAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> anaAtt;
};
