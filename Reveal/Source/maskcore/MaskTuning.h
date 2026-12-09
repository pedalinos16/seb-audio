#pragma once
// Reveal / maskcore - central model constants and processing tuning (spec section 9).
// Every constant of the psychoacoustic model lives here, with its source. Equations: docs/psychoacoustic_model.md.
// Change values here (or override at runtime via MaskTuning) to refine the model against new data or listening tests;
// no other file contains model constants.
namespace maskcore {

struct MaskTuning {
    // ---- level calibration -------------------------------------------------------------------------------------
    double fullScaleSineDbSpl = 90.0;     // "0 dBFS = X dB SPL": a full-scale sine (peak 1.0) has this SPL (70..110)

    // ---- analysis grid ------------------------------------------------------------------------------------------
    double hopMs = 2.5;                   // analysis hop (spec: 2-5 ms)
    double camLo = 0.75, camStep = 0.5;   // ERB-number grid of the excitation pattern: 0.75 .. 41.75 Cam = 83 channels
    int    numChannels = 83;              //   (19.6 Hz .. 20.6 kHz); channels above Nyquist are left empty
    double loudCamLo = 1.8, loudCamHi = 38.9;   // loudness is integrated over 50 Hz .. 15 kHz only (ANSI S3.4-2007)
    // multi-resolution spectrum (Glasberg & Moore 2002): band edges [Hz] and Hann window lengths [ms]
    double resEdgesHz[7] = {0.0, 80.0, 500.0, 1250.0, 2540.0, 4050.0, 1.0e9};
    double resWindowMs[6] = {64.0, 32.0, 16.0, 8.0, 4.0, 2.0};
    bool   reassign = true;               // frequency reassignment of FFT bins (line spectrum for tonal components)

    // ---- excitation (ANSI S3.4-2007 / Glasberg & Moore 1990 roex(p)) -------------------------------------------
    double plSlope = 0.35;                // p_l = p_u - plSlope * (p_u / p_u(1 kHz)) * (X - plRefDb)
    double plRefDb = 51.0;                // X = component level per ERB [dB]
    double plMin = 0.1;                   // floor of p_l at very high levels
    double gMaxUpper = 2.0;               // components more than g = 2 above a filter centre are ignored (ANSI)
    double roexUMax = 35.0;               // (1+u)e^-u is treated as 0 for u > roexUMax (< -136 dB)
    double excitationFloorDb = -40.0;     // contributions of single components below this excitation are skipped
                                          // (44 dB below the internal threshold; speed only)

    // ---- specific loudness (Moore, Glasberg & Baer 1997; ANSI S3.4-2007) ---------------------------------------
    double C = 0.046871;                  // ANSI S3.4-2007 (monaural; diotic loudness = 2 x integral, Cam step)
    double alphaHigh = 0.2;               // exponent above 500 Hz
    double eThrqDbHigh = 3.73;            // internal threshold excitation >= 500 Hz [dB]
    double highLevelE = 1.0e10;           // above: N' = C (E / 1.0707)^0.2
    double highLevelDiv = 1.0707;
    double plExp = 0.3;                   // exponent of (E_THRN / E_SIG) in MGB97 eq. 17/19
    double lowExp = 1.5;                  // exponent of the near-threshold factor (2E/(E+E_THR))

    // ---- detection -------------------------------------------------------------------------------------------------
    // Diotic detection advantage: a sound heard with both ears is detected about 2-3 dB below the monaural threshold
    // (binaural summation at threshold). Applied to the absolute-threshold term of the audibility margin (not to the
    // loudness law). Value: mean offset between the monaural model threshold and ISO 226:2003 T_f, 100 Hz - 10 kHz.
    double dioticDetectionDb = 2.5;

    // ---- masking ------------------------------------------------------------------------------------------------
    // K(f): signal-to-noise excitation ratio at masked threshold (MGB97 Fig. 9); -3 dB >= 1 kHz, polynomial below
    double kHighDb = -3.0;
    // tonal maskers mask less than noise maskers: effective K = K - tonality * tonalOffsetDb. 18 dB = the tone-masking-
    // noise offset of ISO 11172-3 psychoacoustic model 2 (noise maskers keep MGB97's K, so a pure-tone masker's
    // threshold lies about 21 dB below its excitation; Johnston 1988: 14.5 + z = 23 dB at 1 kHz)
    double tonalOffsetDb = 18.0;
    // tonality estimate (unpredictability, cf. ISO 11172-3 model 2): c = |X_t - X_pred| / (|X_t| + |X_pred|) per bin,
    // X_pred = X one window length earlier, advanced by the reassigned frequency; c is averaged per channel with the
    // excitation weights, tonality = clamp((cNoise - c) / (cNoise - cTone), 0, 1), smoothed with tonalityTauMs.
    // Independent Gaussian noise gives mean c = 0.71, a steady tone c < 0.05.
    double cNoise = 0.6, cTone = 0.15, tonalityTauMs = 30.0;

    // forward masking (Jesteadt, Bacon & Lehman 1982): M = a (b - log10 dt[ms]) (L_SL - c), dB above quiet threshold
    double fwdA = 0.2, fwdB = 2.3, fwdC = 20.0;   // b = log10(200 ms): forward masking ends after ~200 ms
    // backward masking (same form, much shorter: ends after 10^bwdB ms ~ 20 ms; uses analysis lookahead)
    double bwdA = 0.3, bwdB = 1.3, bwdC = 20.0;
    double bwdLookaheadMs = 20.0;
    // how simultaneous, forward and backward masking combine: powers of the noise-equivalent excitations are added

    // ---- Level model (calibration-free alternative) ----------------------------------------------------------------
    // audible fraction of a band = 1 / (1 + offset x E_masker / E_target); 0 dB: a masker as strong as the target in
    // that band removes half of it (loss 3 dB); level-independent filter slopes, no absolute threshold
    double levelModelOffsetDb = 0.0;

    // ---- time integration (Glasberg & Moore 2002) ---------------------------------------------------------------
    double stlAttackMs = 21.7, stlReleaseMs = 49.5;   // short-term loudness (0.045 / 0.02 per 1 ms)
    double ltlAttackMs = 99.5, ltlReleaseMs = 1999.5; // long-term loudness (0.01 / 0.0005 per 1 ms)

    // ---- Bark mode (comparison model: Zwicker / Terhardt) -------------------------------------------------------
    double barkStep = 0.5;                // grid 0.25 .. 24.75 Bark
    double barkLowerSlope = 27.0;         // dB/Bark (Terhardt 1979)
    double barkUpperBase = -24.0, barkUpperFreq = -230.0, barkUpperLevel = 0.2;   // S_u = -24 - 230/f + 0.2 L
    double zwickerS = 0.5, zwickerExp = 0.23, zwickerScale = 0.08;                // N' = 0.08 (E_TQ/E0)^0.23 [...]
    double barkMaskOffsetDb = -5.0;       // masked threshold re excitation for noise maskers in Bark mode

    // ---- unmasking decision defaults (Phase C) -----------------------------------------------------------------
    double audibilityFloorDb = -30.0;     // display floor of the audibility margin
};

inline const MaskTuning& defaultTuning() { static const MaskTuning t{}; return t; }

} // namespace maskcore
