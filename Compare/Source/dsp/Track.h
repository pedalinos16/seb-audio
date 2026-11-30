#pragma once
#include "CompareTuning.h"
#include "Analysis.h"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace compare {
// An immutable, loaded reference track at the session sample rate (stereo; mono files are duplicated).
struct Track {
    std::string name, path;
    double rate = 48000;
    std::vector<float> L, R;
    std::vector<double> blockEnergy;      // K-weighted mean square (channels summed) per 100 ms block
    std::vector<float> overview;          // peak per bucket (kOverviewBuckets)
    std::vector<AnalysisFrame> frames;    // Analysis analysis, one per 100 ms
    Summary summary(int64_t from = 0, int64_t to = 0) const;   // whole track or [from, to)
    int64_t length() const noexcept { return int64_t(L.size()); }
    // integrated loudness (BS.1770 gating) of [from, to) samples; whole track when to <= from
    double loudness(int64_t from = 0, int64_t to = 0) const noexcept;
};

// Windowed-sinc sample-rate conversion (offline).
std::vector<float> resample(const float* x, int64_t n, double fromRate, double toRate);
// Builds a track: resamples to `sessionRate` and computes the loudness blocks and the overview.
std::unique_ptr<Track> makeTrack(std::string name, std::string path, const float* L, const float* R, int64_t n, double fileRate, double sessionRate);
// Gated integrated loudness from 100 ms block energies (400 ms blocks with 75 % overlap, -70 / -10 LU gates).
double gatedLoudness(const double* blockEnergy, int nBlocks) noexcept;

// Track align: where does the captured original (mono, `n` samples captured at host position `hostPos`) occur in the
// track? Returns offset = track sample index - host position (Mirror plays track at hostPos + offset) and the
// normalised correlation score (0..1).
struct AlignResult { int64_t offset = 0; double score = 0; };
AlignResult findAlignment(const float* orig, int n, int64_t hostPos, const Track& t);
}
