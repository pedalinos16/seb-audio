# Listening examples — Fix Clip

8 s excerpts (6–14 s of each case), mono, 48 kHz FLAC: `__before` (corrupted input), `__after` (processed), `__removed` (output removed only).
Recordings: see tools/test_corpus/SOURCES.md (LibriSpeech CC BY 4.0, Kevin MacLeod CC BY 3.0, Mihai Sorohan CC BY 3.0); the damage is synthetic.

The FLAC files are **not committed** (no audio in the repository). Render them locally: `python3 tools/test_corpus/fetch_corpus.py`, `python3 tools/test_corpus/make_corrupted.py`, build `fix-cli`, then `python3 tools/listening/make_listening.py clip`.

| case | damage | settings |
|---|---|---|
| music_jazz__clip6 | music_jazz + hard clipping 6 dB below the peak | `fix-cli clip (defaults)` |
| speech_f2__clip6 | speech_f2 + hard clipping 6 dB below the peak | `fix-cli clip (defaults)` |
| music_orchestra__clip10 | music_orchestra + hard clipping 10 dB below the peak | `fix-cli clip (defaults)` |
