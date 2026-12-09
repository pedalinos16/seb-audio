// Align ARA scenario for the ARA SDK's ARATestHost (built by tools/align/ara_testhost.sh).
// Document: track "Guide Vox" with the guide file, track "Double" with the dub file, both at song time 0.
// The plug-in instance renders the dub track. Writes the rendered dub (float32 mono, raw) for three states:
//   1. initial placement   2. dub region moved +0.12 s in song time
// (store / restore is covered by the host's generic "Archiving" test case)
// tools/align/ara_testhost.sh evaluates the files against the guide (timing) with align-cli.
#include "TestCases.h"
#include "TestHost.h"
#include "ARA_Library/Utilities/ARASamplePositionConversion.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

namespace {
std::vector<float> renderRange(PlugInInstance* inst, double rate, double t0, double t1) {
    const auto s0 = ARA::samplePositionAtTime(t0, rate), s1 = ARA::samplePositionAtTime(t1, rate);
    std::vector<float> out(static_cast<size_t>(s1 - s0), 0.0f);
    constexpr int block = 2048;
    inst->startRendering(block, rate);
    for (auto s = s0; s < s1; s += block) {
        const int n = static_cast<int>(std::min<int64_t>(block, s1 - s));
        inst->renderSamples(n, s, &out[static_cast<size_t>(s - s0)]);
    }
    inst->stopRendering();
    return out;
}
// render until two consecutive renders are identical and differ from the unprocessed dub (alignment finished)
std::vector<float> renderSettled(PlugInInstance* inst, double rate, double t0, double t1, const std::vector<float>& unprocessed, bool expectChange) {
    std::vector<float> prev;
    for (int i = 0; i < 240; ++i) {
        auto cur = renderRange(inst, rate, t0, t1);
        double d = 0; for (size_t k = 0; k < cur.size() && k < unprocessed.size(); ++k) d += std::abs(cur[k] - unprocessed[k]);
        if (cur == prev && (!expectChange || d > 1.0)) return cur;
        prev = std::move(cur);
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    ARA_LOG("AlignGuideDub: rendering did not settle");
    return prev;
}
void writeRaw(const std::string& path, const std::vector<float>& x) {
    if (FILE* f = std::fopen(path.c_str(), "wb")) { std::fwrite(x.data(), sizeof(float), x.size(), f); std::fclose(f); }
    ARA_LOG("AlignGuideDub: wrote %s (%lu samples)", path.c_str(), static_cast<unsigned long>(x.size()));
}
}

void testAlignGuideDub(PlugInEntry* plugInEntry, const AudioFileList& audioFiles) {
    ARA_LOG("*** testing Align guide / dub ***");
    ARA_INTERNAL_ASSERT(audioFiles.size() >= 2);
    const char* outDir = std::getenv("ALIGN_ARA_OUT");
    const std::string dir = outDir ? outDir : ".";
    const std::string docName = "AlignGuideDub";
    auto testHost = std::make_unique<TestHost>();
    testHost->addDocument(docName, plugInEntry->getARAFactory());
    auto* dc = testHost->getDocumentController(docName);
    dc->beginEditing();
    auto* ctx = testHost->addMusicalContext(docName, "Context", { 1.0f, 0.0f, 0.0f });
    auto* guideTrack = testHost->addRegionSequence(docName, "Guide Vox", ctx, { 1.0f, 0.6f, 0.0f });
    auto* dubTrack = testHost->addRegionSequence(docName, "Double", ctx, { 0.9f, 0.4f, 0.8f });
    auto* gSrc = testHost->addAudioSource(docName, audioFiles[0].get(), "align guide source");
    auto* dSrc = testHost->addAudioSource(docName, audioFiles[1].get(), "align dub source");
    auto* gMod = testHost->addAudioModification(docName, gSrc, "guide", "align guide modification");
    auto* dMod = testHost->addAudioModification(docName, dSrc, "dub", "align dub modification");
    const double gDur = gSrc->getDuration(), dDur = dSrc->getDuration();
    testHost->addPlaybackRegion(docName, gMod, ARA::kARAPlaybackTransformationNoChanges, 0.0, gDur, 0.0, gDur, guideTrack, "guide region", {});
    auto* dReg = testHost->addPlaybackRegion(docName, dMod, ARA::kARAPlaybackTransformationNoChanges, 0.0, dDur, 0.0, dDur, dubTrack, "dub region", {});
    dc->endEditing();
    for (auto& src : testHost->getDocument(docName)->getAudioSources()) dc->enableAudioSourceSamplesAccess(src.get(), true);

    auto inst = plugInEntry->createARAPlugInInstanceWithRoles(dc->getDocumentController(), ARA::kARAPlaybackRendererRole);
    auto* renderer = inst->getPlaybackRenderer();
    renderer->addPlaybackRegion(dc->getRef(dReg));
    const double rate = dSrc->getSampleRate();

    // unprocessed dub for comparison (raw samples of the file)
    std::vector<float> dubRaw(static_cast<size_t>(dSrc->getSampleCount()), 0.0f);
    {
        void* ptrs[16] {};
        std::vector<std::vector<float>> chans(static_cast<size_t>(dSrc->getChannelCount()), std::vector<float>(dubRaw.size()));
        for (size_t c = 0; c < chans.size(); ++c) ptrs[c] = chans[c].data();
        audioFiles[1]->readSamples(0, static_cast<int64_t>(dubRaw.size()), ptrs, false);
        for (auto& c : chans) for (size_t i = 0; i < dubRaw.size(); ++i) dubRaw[i] += c[i] / float(chans.size());
    }

    // 1. initial placement
    auto out1 = renderSettled(inst.get(), rate, 0.0, dDur, dubRaw, true);
    writeRaw(dir + "/ara_initial.f32", out1);

    // 2. move the dub region +0.12 s
    dc->beginEditing();
    dReg->setStartInPlaybackTime(0.12);
    dc->updatePlaybackRegionProperties(dReg);
    dc->endEditing();
    std::vector<float> shifted(dubRaw.size() + size_t(0.12 * rate), 0.0f);
    std::copy(dubRaw.begin(), dubRaw.end(), shifted.begin() + long(0.12 * rate));
    auto out2 = renderSettled(inst.get(), rate, 0.0, 0.12 + dDur, shifted, true);
    writeRaw(dir + "/ara_moved.f32", out2);

    ARA_LOG("AlignGuideDub: done");
}
