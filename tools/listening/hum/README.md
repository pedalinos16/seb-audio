# Listening examples — Fix Hum

8 s excerpts (6–14 s of each case), mono, 48 kHz FLAC: `__before` (corrupted input), `__after` (processed), `__removed` (output removed only).
Recordings: see tools/test_corpus/SOURCES.md (LibriSpeech CC BY 4.0, Kevin MacLeod CC BY 3.0, Mihai Sorohan CC BY 3.0); the damage is synthetic.

| case | damage | settings |
|---|---|---|
| speech_m1__50hz_10db | speech_m1 + 50 Hz hum, 10 dB below the signal | `fix-cli hum (defaults)` |
| music_jazz__60hz_10db | music_jazz + 60 Hz hum, 10 dB below the signal | `fix-cli hum (defaults)` |
| music_trumpet__50hz_10db | music_trumpet + 50 Hz hum, 10 dB below the signal | `fix-cli hum --protect` |
