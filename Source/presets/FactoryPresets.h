#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <functional>
#include <map>
#include <vector>

// Factory presets shared by all Seb Audio plug-ins.
// Program 0 is "Default" (every parameter at its default). A preset first resets all parameters to their defaults
// (except the ones in `keep`, e.g. bypass / oversampling), then applies its own values. Exposed to hosts as programs
// (AU factory presets, VST3 program list) and in the plug-in header.
namespace sa {
struct Preset {
    juce::String name;                                     // "Category: Name" shows as a sub-menu in the header
    std::vector<std::pair<juce::String, float>> values;    // parameter id -> real value (choices: index, bools: 0/1)
};

class PresetBank {
public:
    PresetBank(std::vector<Preset> p = {}) : presets(std::move(p)) {}
    std::vector<Preset> presets;               // without "Default"
    juce::StringArray keep { "bypass" };       // parameters a preset never touches
    std::function<void()> onApplied;           // e.g. clear GUI-only state after a preset

    int count() const noexcept { return int(presets.size()) + 1; }
    juce::String name(int i) const { return i <= 0 ? juce::String("Default") : presets[size_t(i - 1)].name; }
    int current() const noexcept { return cur; }

    // apply program i to the processor's parameters (message thread); returns false if unchanged / invalid
    bool apply(juce::AudioProcessor& p, int i, juce::UndoManager* um = nullptr) {
        if (i < 0 || i >= count()) return false;
        if (um) um->beginNewTransaction("Preset " + name(i));
        auto set = [](juce::RangedAudioParameter* r, float norm) {
            if (std::abs(r->getValue() - norm) < 1.0e-7f) return;
            r->beginChangeGesture(); r->setValueNotifyingHost(norm); r->endChangeGesture();
        };
        std::map<juce::String, float> vals;
        if (i > 0) for (auto& [id, v] : presets[size_t(i - 1)].values) vals[id] = v;
        for (auto* prm : p.getParameters()) {
            auto* r = dynamic_cast<juce::RangedAudioParameter*>(prm);
            if (r == nullptr || keep.contains(r->getParameterID())) continue;
            const auto it = vals.find(r->getParameterID());
            set(r, it != vals.end() ? r->convertTo0to1(it->second) : r->getDefaultValue());
        }
        cur = i;
        if (onApplied) onApplied();
        return true;
    }
    // host-initiated program change: only act on a real change (hosts may re-send the current program on load)
    void hostSelect(juce::AudioProcessor& p, int i, juce::UndoManager* um) {
        if (i == cur) return;
        if (juce::MessageManager::existsAndIsCurrentThread()) apply(p, i, um);
        else { cur = i; juce::MessageManager::callAsync([this, &p, i, um] { cur = -1; apply(p, i, um); }); }
    }

    // self-check (tests): ids that do not exist or values outside their parameter range
    juce::StringArray problems(juce::AudioProcessor& p) const {
        juce::StringArray out;
        std::map<juce::String, juce::RangedAudioParameter*> byId;
        for (auto* prm : p.getParameters()) if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(prm)) byId[r->getParameterID()] = r;
        for (auto& pr : presets)
            for (auto& [id, v] : pr.values) {
                auto it = byId.find(id);
                if (it == byId.end()) { out.add(pr.name + ": unknown id " + id); continue; }
                const auto& rg = it->second->getNormalisableRange();
                if (v < rg.start - 1e-4f || v > rg.end + 1e-4f) out.add(pr.name + ": " + id + " out of range");
            }
        return out;
    }

private:
    int cur = 0;
};
} // namespace sa

// Adds the AudioProcessor program overrides backed by a PresetBank member called `presetBank`
// and an UndoManager member called `undo`.
#define SA_PRESET_PROGRAMS                                                                                    \
    int getNumPrograms() override { return presetBank.count(); }                                              \
    int getCurrentProgram() override { return presetBank.current(); }                                         \
    void setCurrentProgram(int i) override { presetBank.hostSelect(*this, i, &undo); }                        \
    const juce::String getProgramName(int i) override { return presetBank.name(i); }                         \
    void changeProgramName(int, const juce::String&) override {}
