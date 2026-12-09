#pragma once
// Align — central tuning file. Every constant that shapes the alignment result lives here, so results can be compared
// with the reference (tools/align/compare_align.py) and tuned without touching DSP code (docs/calibration_guide.md).
// Times in ms, levels in dB, weights unitless.
namespace align::tune {

// ---- feature extraction (Features.cpp) ----
inline constexpr double kHopMs = 5.0;            // analysis hop (frame rate 200 Hz)
inline constexpr double kWinMs = 32.0;           // analysis window (Hann), zero-padded to a power of two
inline constexpr int kNumMel = 40;               // mel bands
inline constexpr double kMelLoHz = 80.0, kMelHiHz = 8000.0;
inline constexpr int kNumMfcc = 12;              // c1..c12 (c0 = level is dropped -> level robust)
inline constexpr double kLogFloorDb = -80.0;     // log-mel floor relative to the file's loudest frame
inline constexpr double kOnsetSmoothMs = 10.0;   // onset-strength smoothing
inline constexpr double kOnsetMeanMs = 60.0;     // local mean removed from the flux (adaptive onset threshold)

// ---- frame distance (Dtw.cpp) ----
inline constexpr double kWMfcc = 1.0;            // normalised MFCC distance weight
inline constexpr double kWFlux = 0.35;           // spectral-flux difference weight
inline constexpr double kWOnset = 0.5;           // onset-strength difference weight
inline constexpr double kWDelta = 0.5;           // MFCC delta (spectral motion) weight
inline constexpr double kSilenceCost = 0.25;     // cost when both frames are silent (no noise-to-noise matching)
inline constexpr double kMismatchCost = 2.5;     // cost when exactly one of the frames is voiced

// ---- dynamic time warping ----
inline constexpr double kStepPenaltyRigid = 0.6; // penalty of a non-diagonal step at Flexibility 0 %
inline constexpr double kStepPenaltyLoose = 0.04;// ... at Flexibility 100 %
inline constexpr int kCoarseFactor = 4;          // multiscale: coarse frames = 4 fine frames (20 ms)
inline constexpr int kFineRadius = 6;            // multiscale: fine search radius around the projected coarse path (frames)
inline constexpr double kMultiscaleCells = 3.0e6;
inline constexpr double kOffsetCostPer100Ms = 0.08; // prior: takes are nearly in sync -> cost per 100 ms of offset at Max shift
                                                    // 250 ms (scaled by 250 / Max shift: a large Max shift weakens it)// use multiscale above this many DTW cells

// ---- warp path post-processing (WarpMap.cpp) ----
inline constexpr double kSmoothMsRigid = 160.0;  // offset smoothing (Gaussian sigma) at Flexibility 0 %
inline constexpr double kSmoothMsLoose = 12.0;   // ... at Flexibility 100 %
inline constexpr double kToleranceMaxMs = 80.0;  // tolerance window at Flexibility 0 % (offsets inside it are left alone)
inline constexpr double kTolerancePower = 2.5;   // tolerance = kToleranceMaxMs * (1 - flex)^power
inline constexpr double kMinRate = 0.5, kMaxRate = 2.0;   // local stretch-rate limits (dub s per guide s)
inline constexpr double kOutlierMedianMs = 150.0; // running median over the raw DTW offsets: removes single wrong matches
inline constexpr double kEdgeMedianMs = 30.0;
inline constexpr double kAnchorFadeMs = 400.0;  // influence of the first / last user anchor fades out over this span    // offsets at the edge of a voiced region: median over this span

// ---- voice activity detection (Vad.cpp) ----
inline constexpr double kVadMarginDb = 14.0;     // voiced if frame level > noise floor + margin ...
inline constexpr double kVadBelowPeakDb = 45.0;  // ... and > loud level (95th percentile) - this
inline constexpr double kVadSoftDb = 4.0;        // soft voicing probability: logistic width
inline constexpr double kVadHangMs = 60.0;       // hold after the level drops
inline constexpr double kVadMinGapMs = 120.0;    // shorter gaps are bridged (no pause)
inline constexpr double kVadMinRegionMs = 40.0;  // shorter regions are dropped

// ---- transient protection ----
inline constexpr double kOnsetPeakThresh = 0.35; // onset peaks above this (onset strength is 95th-percentile normalised)
inline constexpr double kOnsetMinSpacingMs = 60.0;
inline constexpr double kProtectPreMs = 5.0;     // protected span before an onset
inline constexpr double kProtectPostMs = 35.0;   // protected span after an onset (consonant / attack)

// ---- time stretch (Stretcher.cpp) ----
inline constexpr double kWsolaWinMs = 12.0;     // WSOLA piece length = splice cross-fade, hop = half
inline constexpr double kWsolaSearchMs = 12.0;  // WSOLA: search +- around the mapped position (one period of 83 Hz)
inline constexpr double kWsolaHoldMs = 12.0;   // inside a vowel the dub runs on untouched while within this of the map
inline constexpr double kWsolaQuietDb = 20.0;   // jumps only where the dub is this far below its loud level (or at onsets)
inline constexpr double kWsolaDistancePenalty = 0.3;   // correlation given up per search span of distance
inline constexpr double kStretchWinMs = 21.0;    // phase-vocoder window (rounded to a power of two: 1024 @ 48 kHz)
inline constexpr int kStretchOverlap = 4;        // hop = window / 4
inline constexpr int kPeakRadius = 2;            // spectral peak = local maximum over +-2 bins (identity phase locking)
inline constexpr double kResetOnsetThresh = 0.5; // phase reset at dub onsets above this strength (transient preservation)
inline constexpr double kPitchStretchPeriods = 4.5; // window when pitch correction is active: this many periods of the
                                                    // dub's median f0 (harmonics resolved), 21..43 ms
inline constexpr double kEnvelopeLifterMs = 1.2; // formant envelope: cepstral lifter (quefrency cut-off)

// ---- pitch tracking (Pitch.cpp) ----
inline constexpr double kPitchWinMs = 40.0;      // YIN integration window
inline constexpr double kPitchMinHz = 55.0, kPitchMaxHz = 1100.0;
inline constexpr double kPitchBinCents = 20.0;   // HMM pitch grid
inline constexpr double kPitchMaxJumpCents = 200.0; // largest pitch change per 5 ms frame in the HMM
inline constexpr double kPitchSwitchProb = 0.01; // voiced <-> unvoiced transition probability per frame

// ---- pitch alignment (PitchLevel.cpp) ----
inline constexpr double kNoteMedianMs = 200.0;   // "Keep vibrato": note pitch = median over this window (vibrato removed)
inline constexpr double kNoteSmoothMs = 70.0;    // ... then Gaussian smoothing (sigma)
inline constexpr double kCorrSmoothMs = 4.0;     // final smoothing of the correction curve (sigma)
inline constexpr double kCorrRampMs = 6.0;       // correction fades in / out at the edges of voiced regions

// ---- level alignment ----
inline constexpr double kLevelWinMs = 30.0;      // RMS window of the loudness contour
inline constexpr double kLevelSmoothMs = 25.0;   // gain smoothing (sigma)
inline constexpr double kLevelMaxDb = 12.0;      // gain limit
inline constexpr double kLevelFloorDb = -50.0;   // frames below loud level - this are not matched (pauses, noise)
}
