#pragma once
#include "HoursProcessor.h"
#include "gui/PeqLookAndFeel.h"

class HoursEditor : public juce::AudioProcessorEditor, private juce::Timer, private juce::TableListBoxModel {
public:
    explicit HoursEditor(HoursProcessor&);
    ~HoursEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    static inline const juce::Colour kSignature { 0xffff8fcf };
private:
    void timerCallback() override;
    // log table
    int getNumRows() override;
    void paintRowBackground(juce::Graphics&, int row, int w, int h, bool selected) override;
    void paintCell(juce::Graphics&, int row, int col, int w, int h, bool selected) override;
    void cellDoubleClicked(int row, int col, const juce::MouseEvent&) override;
    const hours::Segment* rowSeg(int row) const;
    void renameTask(int t);
    void editNote(int segIndex);
    juce::String csv() const;
    juce::String htmlReport() const;
    juce::String summary() const;
    void exportFile(const juce::String& ext, const juce::String& content);
    void applySettings();
    HoursProcessor& proc;
    peq::ui::PeqLookAndFeel lnf;
    peq::ui::HeaderControls headerCtl;
    juce::TextButton pauseB { "PAUSE" }, minusB { "-5 MIN" }, plusB { "+5 MIN" }, bgB { "COUNT IN BACKGROUND" },
        csvB { "EXPORT CSV" }, reportB { "EXPORT REPORT" }, copyB { "COPY SUMMARY" };
    juce::OwnedArray<juce::TextButton> taskB;
    juce::ComboBox idleBox;
    juce::TextEditor nameE, whoE, rateE, currencyE, budgetE;
    juce::Label nameL, whoL, rateL, budgetL, idleL, tasksL, logL;
    juce::TableListBox table { "log", this };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::Rectangle<int> header, status, clockPanel, statsPanel, setPanel, taskPanel, logPanel, clockArea, statsArea;
    int lastRows = -1;
};
