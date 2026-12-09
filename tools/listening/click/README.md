# Listening examples — Fix Click

8 s excerpts (6–14 s of each case), mono, 48 kHz FLAC: `__before` (corrupted input), `__after` (processed), `__removed` (output removed only).
Recordings: see tools/test_corpus/SOURCES.md (LibriSpeech CC BY 4.0, Kevin MacLeod CC BY 3.0, Mihai Sorohan CC BY 3.0); the damage is synthetic.

The FLAC files are **not committed** (no audio in the repository). Render them locally: `python3 tools/test_corpus/fetch_corpus.py`, `python3 tools/test_corpus/make_corrupted.py`, build `fix-cli`, then `python3 tools/listening/make_listening.py click`.

| case | damage | settings |
|---|---|---|
| music_orchestra__clicks | music_orchestra + 60 synthetic clicks | `fix-cli click (defaults)` |
| music_jazz__clicks | music_jazz + 60 synthetic clicks | `fix-cli click (defaults)` |
| speech_m1__mouth | speech_m1 + 40 synthetic mouth clicks | `fix-cli click --mode mouth` |
