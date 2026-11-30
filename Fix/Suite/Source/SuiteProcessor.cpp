#include "SuiteProcessor.h"
#include "SuiteEditor.h"
#include "HumProcessor.h"
#include "PlosiveProcessor.h"
#include "BreathProcessor.h"
#include "ClickProcessor.h"
#include "CrackleProcessor.h"
#include "ClipProcessor.h"
#include "NoiseProcessor.h"

using namespace fixsuite;

std::vector<sa::Preset> fixsuite::factoryPresets() {
    auto p = [](const char* n, std::initializer_list<int> st) {
        sa::Preset x { n, {} }; for (int s : st) x.values.push_back({ onId(s), 1.0f }); return x;
    };
    // stations: 0 hum, 1 plosive, 2 breath, 3 click, 4 crackle, 5 clip, 6 noise (the module settings stay as they are)
    return {
        p("Dialogue: Hum + Noise", { 0, 6 }),
        p("Dialogue: Full Cleanup (Hum, Plosive, Noise, Breath)", { 0, 1, 6, 2 }),
        p("Dialogue: Interview Rescue (Clip, Plosive, Noise)", { 5, 1, 6 }),
        p("Voice-Over: Mouth Clicks + Breaths (set Click to Mouth)", { 3, 2 }),
        p("Podcast: Plosive + Noise", { 1, 6 }),
        p("Vinyl: Click + Crackle", { 3, 4 }),
        p("Vinyl: Click + Crackle + Noise", { 3, 4, 6 }),
        p("Music: Declip + Click", { 5, 3 }),
    };
}

static juce::AudioProcessorValueTreeState::ParameterLayout createLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    for (int i = 0; i < kStations; ++i) l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { onId(i), 1 }, juce::String(kNames[size_t(i)]) + " On", false));
    l.add(std::make_unique<juce::AudioParameterBool>(juce::ParameterID { kBypass, 1 }, "Bypass", false));
    return l;
}

static juce::uint32 pack(const std::array<int, kStations>& o) { juce::uint32 v = 0; for (int i = 0; i < kStations; ++i) v |= juce::uint32(o[size_t(i)] & 0xf) << (4 * i); return v; }

SuiteProcessor::SuiteProcessor()
    : AudioProcessor(BusesProperties().withInput("Input", juce::AudioChannelSet::stereo(), true).withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, &undo, "PARAMS", createLayout()) {
    mods = { std::unique_ptr<juce::AudioProcessor>(new HumProcessor()), std::unique_ptr<juce::AudioProcessor>(new PlosiveProcessor()),
             std::unique_ptr<juce::AudioProcessor>(new BreathProcessor()), std::unique_ptr<juce::AudioProcessor>(new ClickProcessor()),
             std::unique_ptr<juce::AudioProcessor>(new CrackleProcessor()), std::unique_ptr<juce::AudioProcessor>(new ClipProcessor()),
             std::unique_ptr<juce::AudioProcessor>(new NoiseProcessor()) };
    for (int i = 0; i < kStations; ++i) { on[size_t(i)] = apvts.getRawParameterValue(onId(i)); apvts.addParameterListener(onId(i), this); mods[size_t(i)]->addListener(this); }
    bypass = apvts.getRawParameterValue(kBypass);
    packedOrder = pack(kDefaultOrder);
    uiState.setProperty("width", 1220, nullptr);
    uiState.setProperty("height", 720, nullptr);
    uiState.setProperty("page", kDefaultOrder[0], nullptr);
}

SuiteProcessor::~SuiteProcessor() {
    for (int i = 0; i < kStations; ++i) { apvts.removeParameterListener(onId(i), this); mods[size_t(i)]->removeListener(this); }
    cancelPendingUpdate();
}

bool SuiteProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
    const auto in = l.getMainInputChannelSet(), out = l.getMainOutputChannelSet();
    return in == out && (out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo());
}

std::array<int, kStations> SuiteProcessor::order() const noexcept {
    std::array<int, kStations> o {}; const auto v = packedOrder.load();
    for (int i = 0; i < kStations; ++i) o[size_t(i)] = int((v >> (4 * i)) & 0xf);
    return o;
}

void SuiteProcessor::setOrder(const std::array<int, kStations>& o) {
    std::array<bool, kStations> seen {};   // must be a permutation
    for (int s : o) { if (s < 0 || s >= kStations || seen[size_t(s)]) return; seen[size_t(s)] = true; }
    packedOrder = pack(o);
    if (onChainChanged) onChainChanged();
}

void SuiteProcessor::move(int stationIdx, int delta) {
    auto o = order(); const auto it = std::find(o.begin(), o.end(), stationIdx); if (it == o.end()) return;
    const int pos = int(it - o.begin()), to = pos + delta; if (to < 0 || to >= kStations) return;
    std::swap(o[size_t(pos)], o[size_t(to)]); setOrder(o);
}

int SuiteProcessor::activeLatency() const noexcept {
    int sum = 0; for (int i = 0; i < kStations; ++i) if (isOn(i)) sum += mods[size_t(i)]->getLatencySamples();
    return sum;
}

void SuiteProcessor::handleAsyncUpdate() {
    setLatencySamples(activeLatency());
    if (onChainChanged) onChainChanged();
}

void SuiteProcessor::setNonRealtime(bool offline) noexcept {
    AudioProcessor::setNonRealtime(offline);
    for (auto& m : mods) m->setNonRealtime(offline);
}

void SuiteProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    currentRate = sampleRate;
    const int nch = juce::jmax(1, juce::jmin(2, getTotalNumOutputChannels()));
    int all = 0;
    for (auto& m : mods) {
        m->setPlayConfigDetails(nch, nch, sampleRate, samplesPerBlock);
        m->setProcessingPrecision(getProcessingPrecision());
        m->prepareToPlay(sampleRate, samplesPerBlock);
        all += m->getLatencySamples();
    }
    dryLen = all + samplesPerBlock + 1; dry.setSize(2, dryLen); dry.clear(); dryPos = 0;
    wasOn.fill(false);
    setLatencySamples(activeLatency());
}

void SuiteProcessor::reset() {
    for (auto& m : mods) m->reset();
    dry.clear(); dryPos = 0;
}

template <typename T>
void SuiteProcessor::processT(juce::AudioBuffer<T>& buffer) {
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples(), nch = juce::jmin(2, getTotalNumOutputChannels(), buffer.getNumChannels());
    for (int c = nch; c < buffer.getNumChannels(); ++c) buffer.clear(c, 0, n);
    if (nch == 0 || n == 0) return;
    // dry history (bypass = the input delayed by the latency the host compensates)
    const int lat = activeLatency(), start = dryPos;
    for (int c = 0; c < nch; ++c) { const T* x = buffer.getReadPointer(c); double* d = dry.getWritePointer(c); for (int j = 0, p = start; j < n; ++j, p = p + 1 == dryLen ? 0 : p + 1) d[p] = double(x[j]); }
    dryPos = (start + n) % dryLen;
    if (bypass->load() > 0.5f) {
        for (int c = 0; c < nch; ++c) { T* y = buffer.getWritePointer(c); const double* d = dry.getReadPointer(c);
            for (int j = 0; j < n; ++j) { int p = start + j - lat; while (p < 0) p += dryLen; y[j] = T(d[p % dryLen]); } }
        wasOn.fill(false);   // stations start from a clean history after the bypass
        return;
    }
    for (int s : order()) {
        const bool a = isOn(s);
        if (a && !wasOn[size_t(s)]) mods[size_t(s)]->reset();   // switched on: no stale history from before
        wasOn[size_t(s)] = a;
        if (a) mods[size_t(s)]->processBlock(buffer, noMidi);
    }
}

void SuiteProcessor::processBlock(juce::AudioBuffer<float>& b, juce::MidiBuffer&) { processT(b); }
void SuiteProcessor::processBlock(juce::AudioBuffer<double>& b, juce::MidiBuffer&) { processT(b); }

void SuiteProcessor::getStateInformation(juce::MemoryBlock& dest) {
    juce::ValueTree root("FixSuiteState");
    root.setProperty("version", 1, nullptr);
    juce::StringArray ord; for (int s : order()) ord.add(kIds[size_t(s)]);
    root.setProperty("order", ord.joinIntoString(","), nullptr);
    root.addChild(apvts.copyState(), -1, nullptr);
    root.addChild(uiState.createCopy(), -1, nullptr);
    for (int i = 0; i < kStations; ++i) {
        juce::MemoryBlock mb; mods[size_t(i)]->getStateInformation(mb);
        juce::ValueTree st("Station"); st.setProperty("id", kIds[size_t(i)], nullptr); st.setProperty("state", mb.toBase64Encoding(), nullptr);
        root.addChild(st, -1, nullptr);
    }
    if (auto xml = root.createXml()) copyXmlToBinary(*xml, dest);
}

void SuiteProcessor::setStateInformation(const void* data, int size) {
    auto xml = getXmlFromBinary(data, size);
    if (!xml) return;
    auto root = juce::ValueTree::fromXml(*xml);
    if (!root.hasType("FixSuiteState")) return;
    if (auto p = root.getChildWithName(apvts.state.getType()); p.isValid()) apvts.replaceState(p);
    if (auto ui = root.getChildWithName("UI"); ui.isValid()) uiState.copyPropertiesFrom(ui, nullptr);
    {   // order by id; unknown / missing ids fall back to the default order
        const auto ids = juce::StringArray::fromTokens(root.getProperty("order").toString(), ",", "");
        std::array<int, kStations> o {}; int n = 0; std::array<bool, kStations> used {};
        for (auto& id : ids) for (int i = 0; i < kStations; ++i) if (id == kIds[size_t(i)] && !used[size_t(i)] && n < kStations) { o[size_t(n++)] = i; used[size_t(i)] = true; }
        for (int s : kDefaultOrder) if (!used[size_t(s)] && n < kStations) { o[size_t(n++)] = s; used[size_t(s)] = true; }
        setOrder(o);
    }
    for (const auto& st : root)
        if (st.hasType("Station"))
            for (int i = 0; i < kStations; ++i)
                if (st.getProperty("id").toString() == kIds[size_t(i)]) {
                    juce::MemoryBlock mb; if (mb.fromBase64Encoding(st.getProperty("state").toString())) mods[size_t(i)]->setStateInformation(mb.getData(), int(mb.getSize()));
                }
    triggerAsyncUpdate();
}

juce::AudioProcessorEditor* SuiteProcessor::createEditor() { return new SuiteEditor(*this); }

#ifndef FIXSUITE_STATE_TESTS
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new SuiteProcessor(); }
#endif
