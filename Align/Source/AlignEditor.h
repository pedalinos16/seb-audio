#pragma once
#include "AlignProcessor.h"
#include "gui/AlignView.h"
#include "ara/AlignARA.h"
#include "gui/PeqLookAndFeel.h"
#include <map>

namespace align::ui {
class Knob : public juce::Slider {
public:
    Knob() : juce::Slider(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow) {
        setTextBoxStyle(juce::Slider::TextBoxBelow, false, 74, 16);
        setColour(juce::Slider::textBoxTextColourId, peq::ui::colours::curve);
        setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
        setColour(juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    }
    void mouseDoubleClick(const juce::MouseEvent&) override { showTextBox(); }
};

// batch list: one row per dub with state and progress
class DubList : public juce::ListBox, private juce::ListBoxModel {
public:
    explicit DubList(AlignProcessor&);
    void refresh();
    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged(int lastRow) override;
    std::vector<DubItem> rows;
    juce::Colour signature;
private:
    AlignProcessor& proc;
};
}

namespace align::ui {
// ARA mode: this track's playback regions with their alignment state
class RegionList : public juce::ListBox, private juce::ListBoxModel {
public:
    explicit RegionList(AlignProcessor&);
    void refresh();
    int getNumRows() override;
    void paintListBoxItem(int row, juce::Graphics&, int w, int h, bool selected) override;
    void selectedRowsChanged(int lastRow) override;
    align::ara::Region* selectedRegion() const;
    juce::Colour signature;
private:
    AlignProcessor& proc;
    struct Row { align::ara::Region* ptr; std::shared_ptr<align::ara::Region::Ctl> ctl; juce::String name; bool guide; double meanShiftMs = -1, maxShiftMs = 0; };
    std::vector<Row> rows;               // snapshot: painting never touches a region the host may have deleted
    void* selected = nullptr;
    bool noGuideTrack = false;
};
}

class AlignEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer {
public:
    explicit AlignEditor(AlignProcessor&);
    ~AlignEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray&, int, int) override;
    void mouseDown(const juce::MouseEvent&) override;
    // state of the controls (tests): enabled flags after the last update
    bool canProcess() const { return processB.isEnabled(); }
    bool canExport() const { return exportB.isEnabled(); }
    bool canCancel() const { return cancelB.isEnabled(); }
    bool pitchAmountActive() const;
    bool araLayoutActive() const { return araLayout; }
    bool transferLayoutActive() const { return xferLayout; }
    bool settingsGreyedOut() const { return guideSettingsOff; }   // guide track: the dub tracks' settings count
    juce::String statusText() const { return status; }
private:
    void timerCallback() override;
    void updateControls();
    void chooseGuide(); void chooseDubs(); void exportSelected(bool all);
    struct LabeledKnob { std::unique_ptr<align::ui::Knob> knob; std::unique_ptr<juce::Label> label; };
    LabeledKnob& addKnob(const juce::String& id, const juce::String& name, juce::uint32 colour);
    AlignProcessor& proc;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    align::ui::AlignView view;
    align::ui::DubList list;
    std::map<juce::String, LabeledKnob> knobs;
    juce::Label guideTitle, guideName, dubsTitle, monitorL, viewL, posL, exportL, pitchL;
    juce::TextButton pitchB[3] { juce::TextButton { "OFF" }, juce::TextButton { "CONTOUR" }, juce::TextButton { "NOTES" } };
    juce::TextButton loadGuideB { "LOAD GUIDE" }, addB { "ADD DUBS" }, removeB { "REMOVE" }, processB { "PROCESS" }, cancelB { "CANCEL" },
        exportB { "EXPORT" }, exportAllB { "EXPORT ALL" }, beforeB { "BEFORE" }, afterB { "AFTER" }, fitB { "FIT" }, playB { "PLAY" };
    juce::TextButton monB[4] { juce::TextButton { "GUIDE" }, juce::TextButton { "DUB" }, juce::TextButton { "ALIGNED" }, juce::TextButton { "GUIDE + ALIGNED" } };
    juce::ComboBox exportFormat;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> header, statusBar, leftPanel, knobPanel;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment>> sAtt;
    juce::String status; bool infoStatus = true;   // info = generated summary, otherwise a message (error / export result)
    int lastChange = -1;
    // ARA mode
    bool araLayout = false;
    void setAraLayout(bool);
    bool xferLayout = false;
    void setTransferLayout(bool);
    juce::TextButton recB { "CLEAR RECORDING" };
    // click: save the aligned dub; drag: drop it straight into the host's arrangement
    struct DragOutButton : juce::TextButton {
        using juce::TextButton::TextButton;
        std::function<juce::File()> makeFile;
        bool dragging = false;
        void mouseDrag(const juce::MouseEvent& e) override {
            if (!dragging && e.getDistanceFromDragStart() > 8 && makeFile) {
                dragging = true;
                const auto f = makeFile();
                if (f.existsAsFile()) juce::DragAndDropContainer::performExternalDragDropOfFiles({ f.getFullPathName() }, false, this);
            }
            if (!dragging) juce::TextButton::mouseDrag(e);
        }
        void mouseUp(const juce::MouseEvent& e) override {
            if (dragging) { dragging = false; setState(buttonNormal); return; }
            juce::TextButton::mouseUp(e);
        }
    };
    DragOutButton xExportB { "EXPORT / DRAG ALIGNED" };
    int lastXferRole = -1;
    bool guideSettingsOff = false;
    juce::StringArray lastXferGuides;
    void exportTransfer();
    align::ui::RegionList regionList;
    juce::Label roleL, guideTrackL, regionsL, araHint;
    juce::TextButton roleGuideB { "GUIDE" }, roleDubB { "DUB" };
    juce::ComboBox guideTrackBox;
    int lastAraChange = -1;
    juce::StringArray lastGuideNames;
};
