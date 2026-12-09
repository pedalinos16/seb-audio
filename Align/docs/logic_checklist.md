# Align in Logic Pro – Testcheckliste (Phase D)

Vorbereitung: `./build.sh` im Repo-Root (baut, testet, installiert `SebAudio_Align.component`, signiert ad hoc, auval).
Erwartung: `auval -v aufx Aln1 SbAu` → "AU VALIDATION SUCCEEDED". Logic neu starten.

| # | Schritt | Erwartet | ok? |
|---|---|---|---|
| 1 | Logic-Projekt, Spur "Guide Vox" mit Lead-Vocal, Spur "Double" mit Doppelung (beide etwa gleiche Startposition) | – | |
| 2 | Auf beiden Spuren Align als Plug-in einsetzen (Audio FX → Seb Audio → Align; Logic bietet ARA-Plug-ins dort an) | Plug-in öffnet, links "THIS TRACK IS THE GUIDE/DUB" | |
| 3 | Guide-Spur: Rolle GUIDE (bei "Guide" im Spurnamen schon gesetzt). Dub-Spur: DUB | Regionsliste der Dub-Spur zeigt "aligning …", dann "aligned" | |
| 4 | Abspielen, Dub-Spur solo und zusammen mit dem Guide | Dub klingt zeitlich am Guide ausgerichtet, ohne Aussetzer | |
| 5 | Flexibility / Max shift / Transient / Pitch ändern | Region wird neu ausgerichtet, Ergebnis hörbar anders | |
| 6 | Dub-Region um ~100 ms verschieben | wird automatisch neu ausgerichtet, bleibt synchron zum Guide | |
| 7 | Guide-Region verschieben oder schneiden | Dub folgt nach erneuter Ausrichtung | |
| 8 | Tempo des Projekts ändern | kein Absturz; Ausrichtung passt danach wieder | |
| 9 | Projekt speichern, Logic beenden, neu öffnen | Rollen/Einstellungen wieder da, Dub wieder ausgerichtet | |
| 10 | Undo / Redo der Verschiebung (Cmd-Z / Shift-Cmd-Z) | kein Absturz, Ergebnis synchron | |
| 11 | Bounce / Export der Dub-Spur | Bounce enthält die ausgerichtete Version | |
| 12 | Zweite Dub-Spur (Backing) mit Align | beide Dubs unabhängig ausgerichtet | |
| 13 | Standalone-App `~/Applications/SebAudio_Align.app` öffnen, Guide + 2 Dubs ziehen, Process, Export | Dateien `<dub>_aligned.wav` | |
| 14 | Performance: `python3 tools/align/verify_align.py --cases perf` | Zeit für 3 min notieren (Ziel < 10 s) | |

Falls Logic das Plug-in nicht als ARA anbietet oder abstürzt: Konsole (Console.app, Filter "Logic"/"AudioComponent")
sichern und melden – dann zuerst ein minimales ARA-Testplug-in (JUCE ARA-Demo) bauen, um Host vs. Align zu trennen.
