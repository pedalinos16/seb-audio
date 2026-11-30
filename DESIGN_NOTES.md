# PEQ – Design-Notizen / Zwischenstand (Phase A, Start)

## Stand
- Toolchain im Container: cmake 3.28, g++ 13, ninja, Python (numpy/scipy/matplotlib/soundfile).
- JUCE Linux-Abhängigkeiten installiert. JUCE gepinnt auf Tag `8.0.9` (FetchContent), Catch2 `v3.7.1`.
- `CMakeLists.txt` angelegt (DSP-Kern `peq_dsp` ohne JUCE, Plugin AU/Standalone(/VST3), Tools, Tests).
  Quellcode-Dateien existieren noch NICHT – nächster Schritt.
- AU/auval geht nur auf macOS; hier (Linux) nur Standalone/VST3 + Tests baubar.

## Ergebnis der Filterdesign-Messungen (Python, tools/proto/design_proto.py)
- Bilinear (auch mit Prewarp) bei 44.1 kHz: unbrauchbar für ≤0.1 dB (bis 30 dB Fehler bei hohen Bells).
- Vicanek-artig (Pole per Impulsinvarianz, Zähler per 3-Punkt/LS-Fit) bei 1x: bis mehrere dB Fehler (breite Bells,
  Shelves > 5 kHz). 2. Ordnung digital kann analog bei 1x prinzipiell nicht überall auf 0.1 dB treffen.
- Voller 5-Parameter-Fit (SK-Iteration / Gauss-Newton) instabil, keine Verbesserung → verworfen.
- **Gewählt:** interne Rate ≥ 176.4 kHz (4x bei 44.1/48, 2x bei 88.2/96, 1x ab 176.4) +
  Pole per Impulsinvarianz (z = e^{pT}), ausgedrückt im SVF/BLT-Bereich: s' = tanh(pT/2)
  → g = |s'|, k = -2 Re(s')/|s'| (reelle Pole: g = sqrt(s1 s2), k = -(s1+s2)/g),
  Zähler per gewichteter LS (relativer Fehler) auf |N(u)|, u = (tan(w/2)/g)^2, Basis {1,u,u^2}
  (strukturiert: HP {u^2}, BP {u,u^2}, Notch {(u-uz)^2}, 1. Ordnung {1,u}),
  Faktorisierung: a = sqrt(c2), c = sqrt(c0), b = sqrt(max(c1 + 2ac, 0)).
  SVF (Cytomic TPT): m0 = a, m1 = b - a k, m2 = c - a. 1-Pol-TPT analog: m0 = a, m1 = c - a.
- Messung bei 176.4 kHz, 20 Hz–20 kHz, f0 10 Hz–30 kHz, G ±30 dB, Q 0.025–40:
  Bell max 0.069 dB ✔; Shelf (Q ≤ 10 geklemmt) max 0.087 dB bis f0 = 20 kHz, 0.29 dB bei f0 = 25 kHz/±30 dB/Q=10.
- Oversampling für Zero Latency: polyphase IIR-Allpass-Halbband (HIIR-Designformeln, eigene Implementierung),
  Passband praktisch flach, Phase nicht linear nahe 20 kHz (dokumentieren).
- Modulation: Parameter-Glättung 20 ms, Koeffizienten-Neuberechnung alle 16 Basis-Samples,
  lineare Interpolation von (g,k,m0,m1,m2) pro Sample (SVF stabil für g,k>0).
  Strukturwechsel (Typ/Slope/Placement/On) per 20-ms-Crossfade zwischen zwei Ketten pro Band.

## Nächste Schritte
1. Source/dsp: AnalogPrototype, SectionDesign, Halfband, EqBand, EqEngine (+ Stubs Dynamics/LinearPhase/NaturalPhase/FFT).
2. Tests (Catch2): Magnitude vs. Analog bei 44.1/48/96 kHz, Modulationsstabilität, Halbband, State.
3. Plugin/GUI, peq_render, peq_bench, tools/compare_ir.py, build.sh, README.

## Update: C++-Kern implementiert
- `Source/dsp/AnalogPrototype.{h,cpp}`: Bandtypen, Q-Konvention (kQMode), analoge Sektionen (Bell, Shelves/Tilt
  Ordnung 1–8, Butterworth-Cuts 6–96 dB/Okt., Notch, Band Pass).
- `Source/dsp/SectionDesign.{h,cpp}`: Matched-Design → SVF-Koeffizienten (g,k,m0,m1,m2).
- `tools/quick_design_check.cpp`: Prüfung analog vs. digital bei 176.4 kHz:
  `g++ -std=c++20 -O2 -ISource tools/quick_design_check.cpp Source/dsp/AnalogPrototype.cpp Source/dsp/SectionDesign.cpp`
  Ergebnis: max. Fehler 0.069 dB (Bell/Shelf/Tilt/Cuts, f0 30 Hz–20 kHz, ±30 dB, Q 0.3–4, Slopes 6–48).
- Offen: Halfband-Oversampler, EqBand (SVF-Verarbeitung, Glättung, Crossfade, Placement), EqEngine,
  Plugin/Parameter/GUI, Tests, peq_render, compare_ir.py, build.sh, README.

## Stand nach Phase A (abgeschlossen bis auf Mac-Verifikation)
- Fertig: DSP-Engine, Plugin (APVTS, 24 Bänder), GUI, Analyzer, Tests, peq_render, peq_bench, compare_ir.py, build.sh, README.
- Tests: peq_tests (worst 0.029 dB), peq_state_tests grün. Keine Warnungen im eigenen Code (Linux/GCC 13).
- auval auf dem Mac des Nutzers: AU VALIDATION SUCCEEDED (build.sh, CMake 3.31.6, nur Command Line Tools, kein Xcode). Phase A abgeschlossen. Nächstes: Phase B (Dynamic EQ).

## Phase C/D Fortschritt
- Gemessen: Phase der Matched-SVF-Sektionen vs. analog (176.4 kHz): Bell bis 12°, Shelves ~7°, Low Cut 25°,
  High Cut bis 180° (Zähler-Fit nur auf Betrag) → Natural Phase braucht Korrektur.
- Ansatz Natural Phase: linearphasiges FIR-Halbband-Oversampling (FirHalfband2x, 139/27 Taps, 100 dB,
  Latenz 75.5 Basis-Samples, Phase exakt) + gleiche IIR-Bänder + kurzer FIR-Korrekturfilter auf Basisrate
  (Ziel C(f) = H_analog/H_digital · e^{-jωD}, bis 20 kHz, darüber Übergang zu reiner Verzögerung),
  berechnet im Hintergrund-Thread, Crossfade beim Wechsel. Latenz = Resampler + D (ganzzahlig gerundet).
- Bausteine fertig: FFT.{h,cpp}, FirHalfband.{h,cpp} (tools/quick_firhalfband_check.cpp).
- Nächste Schritte: KernelWorker (Hintergrund-Thread, Triple-Buffer), Natural-Phase-Pfad im EqEngine,
  Parameter phase_mode + lp_res, Latenzmeldung (AsyncUpdater), Tests; dann Linear Phase (partitionierte FFT-Faltung).
- Natural Phase implementiert (NaturalPhase.{h,cpp}, KernelWorker, StereoResponse, Engine-Modi). Tests [natural]:
  worst mag 0.017/0.045/0.019 dB, worst phase 0.63/0.83/0.83 deg (44.1/48/96 kHz), Latenz 140/140/197 Samples
  (3.17/2.92/2.05 ms). LinearPhase.{h,cpp} geschrieben (partitionierte Faltung), Tests + Plugin-Anbindung offen.
- Phase C+D fertig: Natural (Null-Test -66 dB), Linear (5 Auflösungen, exakte Latenz), Plugin-Parameter
  phase_mode/lp_res, Latenz per Timer, GUI-Auswahl, Bench, README. Alle 15 Testfälle grün. auval für C/D
  muss auf dem Mac laufen (build.sh).
