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
- Signature colour per plugin (product name, hero knobs, toggles, main curve glow): Equal `#4fc3f7`, Ess `#c58bff`, Calm `#6fe3c1`,
  Bands `#ffa94d`, Ceiling `#ff6b81`, Press `#8be37a`, Ride `#ffd25e`, Compare `#9aa8ff`.
- Building blocks: `drawHeader()`, `HeaderControls` (Presets · ? · Undo · Redo · A · B · COPY · Bypass), `drawPanel()` (glass group panel),
  `drawStatusBar()` (bottom bar for global settings), `drawLedMeter()`, `strokeGlow()` (curves), `IconButton` (undo, redo,
  power, headphones = listen / delta, gear), `makeSegmented()` (joined mode switches), `styleCaption()` (spaced caps).
- Hero knobs: `slider.getProperties().set("hero", true)` (+ `minText` / `maxText`) for the 1–2 main controls of a plugin.
- Header bar (48 px, design 2): logo "SEB AUDIO", then the plugin name 24 pt in its signature colour; on the right
  Undo · Redo · (A · B · A>B) · Bypass (Bypass always last). Toggle buttons light up in the accent (or the band / signal colour).
- Knobs: rotary with coloured value arc (bipolar ranges grow from the centre), dark gradient body, white pointer; label
  above in 10–10.5 pt caps, value below; double-click = type a value, Alt-click = default.
- **Uniform operation (all plug-ins, enforced in code):** bind every parameter knob with `peq::ui::attachKnob(apvts, id,
  slider)` (or call `peq::ui::polishKnob(slider, param, default)` for other sliders). It sets: double-click = type a value
  (also on plain `juce::Slider`s), Alt+click = parameter default, Shift+drag = fine (velocity mode, 0.12), mouse wheel on;
  sliders without a value box (gain bars) reset on double-click as well. `HeaderControls` adds Cmd+Z / Cmd+Shift+Z for
  every editor that has keyboard focus (Equal and Fix leave the keyboard to the host by design: `EDITOR_WANTS_KEYBOARD_FOCUS
  FALSE`, so there the host's undo applies).
- **Hover help (all plug-ins):** every operable control gets a `setTooltip()` text: what it does, 1–2 sentences, English,
  no usage hints (those are added automatically for knobs: "Double-click: type a value | Alt+click: default | Shift+drag:
  fine"). `HeaderControls` owns a `HelpTooltipWindow` per editor: the bubble appears after 1.5 s beside and below the
  pointer (flipped at the edges), never on top of the control; graph views can give context help by implementing
  `juce::TooltipClient` (example: `EqCurveView::getTooltip()`). The **?** button in the header switches help off / on for
  all Seb Audio plug-ins at once (user settings file `Seb Audio/Settings`, key `showHelp`, default on).
- Control groups in glass panels; global / rarely changed settings in the status bar at the bottom.
- Sizes: default about 940–1060 × 600–680, resizable; a compact mode where it helps (limiter, referencing).
- Screenshots: `docs/v2/<plugin>.png` and each plug-in's `docs/screenshot.png`, rendered by the `*_state_tests` snapshot tests
  (env `<PLUGIN>_SNAPSHOT=path.png`). After a GUI change: `tools/docs/make_screenshots.sh` (all of them at once), then
  `tools/docs/make_manual_pdf.sh` (manual PDF, Chromium A4).

