# Listening examples — Fix Crackle

8 s excerpts (6–14 s of each case), mono, 48 kHz FLAC: `__before` (corrupted input), `__after` (processed), `__removed` (output removed only).
Recordings: see tools/test_corpus/SOURCES.md (LibriSpeech CC BY 4.0, Kevin MacLeod CC BY 3.0, Mihai Sorohan CC BY 3.0); the damage is synthetic.

The FLAC files are **not committed** (no audio in the repository). Render them locally: `python3 tools/test_corpus/fetch_corpus.py`, `python3 tools/test_corpus/make_corrupted.py`, build `fix-cli`, then `python3 tools/listening/make_listening.py crackle`.

| case | damage | settings |
|---|---|---|
| music_orchestra__crackle32 | music_orchestra + synthetic crackle, 300 / s, peaks -32..-12 dBFS | `fix-cli crackle --quality high` |
| speech_f1__crackle32 | speech_f1 + synthetic crackle, 300 / s, peaks -32..-12 dBFS | `fix-cli crackle --quality high` |
