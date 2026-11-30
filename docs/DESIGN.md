# Seb Audio plugin design guide (design 2)

**Rule: the *operation* follows established studio workflows for each plugin type (controls, ranges, gestures, what is
shown where); the *look* is always the shared Seb Audio design below.** No third-party names, logos or assets.

## Look (shared by all plugins)
- Code: `Source/gui/PeqLookAndFeel.{h,cpp}` — every editor uses `peq::ui::PeqLookAndFeel` and `peq::ui::colours`.
- Colours: background `bg #121419`, panels `panel #1c2029`, grid `#252a33`, labels `gridText #79828e`, curves / values
  `curve #f2f4f8`, primary accent `accent #4fc3f7` (the main / original signal), second signal `reference #ffb44d`
  (reference track, side chain, ride), band colours `colours::band(i)` (12-colour palette, also for per-band knob arcs),
  gain reduction / clipping red `#ff5a4f`.
- Graph / display areas: `drawGraphBackground()` (vertical gradient, rounded 4–6 px, thin grid-coloured border); dB grid
  lines in `grid`, scale labels 9.5–10.5 pt in `gridText`, the main curve white 1.6–2 px.
- Window: `drawPluginBackground()` (graphite gradient, top light, fine grain, vignette).
- Signature colour per plugin (product name, hero knobs, toggles, main curve glow): PEQ `#4fc3f7`, Ess `#c58bff`, Calm `#6fe3c1`,
  Bands `#ffa94d`, Ceiling `#ff6b81`, Press `#8be37a`, Rider `#ffd25e`, Compare `#9aa8ff`.
- Building blocks: `drawHeader()`, `HeaderControls` (Undo · Redo · A · B · COPY · Bypass), `drawPanel()` (glass group panel),
  `drawStatusBar()` (bottom bar for global settings), `drawLedMeter()`, `strokeGlow()` (curves), `IconButton` (undo, redo,
  power, headphones = listen / delta, gear), `makeSegmented()` (joined mode switches), `styleCaption()` (spaced caps).
- Hero knobs: `slider.getProperties().set("hero", true)` (+ `minText` / `maxText`) for the 1–2 main controls of a plugin.
- Header bar (48 px, design 2): logo "SEB AUDIO", then the plugin name 24 pt in its signature colour; on the right
  Undo · Redo · (A · B · A>B) · Bypass (Bypass always last). Toggle buttons light up in the accent (or the band / signal colour).
- Knobs: rotary with coloured value arc (bipolar ranges grow from the centre), dark gradient body, white pointer; label
  above in 10–10.5 pt caps, value below; double-click = type a value, Alt-click = default.
- Control groups in glass panels; global / rarely changed settings in the status bar at the bottom.
- Sizes: default about 940–1060 × 600–680, resizable; a compact mode where it helps (limiter, referencing).
- Screenshots: `docs/v2/<plugin>.png` (rendered by the `*_state_tests` snapshot tests, env `<PLUGIN>_SNAPSHOT=path.png`).

