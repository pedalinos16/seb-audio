# Listening examples — Fix Plosive

8 s excerpts (6–14 s of each case), mono, 48 kHz FLAC: `__before` (corrupted input), `__after` (processed), `__removed` (output removed only).
Recordings: see tools/test_corpus/SOURCES.md (LibriSpeech CC BY 4.0, Kevin MacLeod CC BY 3.0, Mihai Sorohan CC BY 3.0); the damage is synthetic.

| case | damage | settings |
|---|---|---|
| speech_m1__pops1 | speech_m1 + 8 synthetic pops | `fix-cli plosive (defaults)` |
| speech_f1__pops2 | speech_f1 + 8 synthetic pops | `fix-cli plosive (defaults)` |
| speech_f2__pops1 | speech_f2 + 8 synthetic pops | `fix-cli plosive --mode strong` |
