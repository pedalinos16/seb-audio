# Listening examples — Fix Noise

8 s excerpts (6–14 s of each case), mono, 48 kHz FLAC: `__before` (corrupted input), `__after` (processed), `__removed` (output removed only).
Recordings: see tools/test_corpus/SOURCES.md (LibriSpeech CC BY 4.0, Kevin MacLeod CC BY 3.0, Mihai Sorohan CC BY 3.0); the damage is synthetic.

The FLAC files are **not committed** (no audio in the repository). Render them locally: `python3 tools/test_corpus/fetch_corpus.py`, `python3 tools/test_corpus/make_corrupted.py`, build `fix-cli`, then `python3 tools/listening/make_listening.py noise`.

| case | damage | settings |
|---|---|---|
| speech_m1__fan10 | speech_m1 + fan noise at 10 dB SNR | `fix-cli noise (defaults)` |
| speech_f1__white0 | speech_f1 + white noise at 0 dB SNR | `fix-cli noise (defaults)` |
| music_jazz__pink20 | music_jazz + pink noise at 20 dB SNR | `fix-cli noise --learn noise_only.wav` |
