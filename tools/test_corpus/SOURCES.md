# Fix test corpus — sources and licences

Only recordings with permissive licences (public domain, CC BY) are used; nothing under a non-commercial or
no-derivatives licence. The audio is **not** stored in this repository: `fetch_corpus.py` downloads it from the
example-data collection of the librosa project (https://github.com/librosa/data, per-file attribution in its
`audio/*.txt`) and cuts 12–20 s excerpts at 48 kHz.

| corpus name | recording | author | licence |
|---|---|---|---|
| speech_f1, speech_m1, speech_f2 | LibriSpeech utterances 198-209-0000, 3436-172162-0000, 5703-47212-0000 | LibriVox volunteers, corpus by V. Panayotov et al. | CC BY 4.0 |
| music_jazz | "Vibe Ace" | Kevin MacLeod (incompetech.com) | CC BY 3.0 |
| music_orchestra | "Dance of the Sugar Plum Fairy" (Tchaikovsky) | Kevin MacLeod (incompetech.com) | CC BY 3.0 |
| music_strings | "Hungarian Dance No. 5" (Brahms) | US Army Strings, via Musopen | Public Domain |
| music_trumpet | "solo-trumpet-06" (Jazz Trumpet Loops Pack) | Mihai Sorohan (freesound.org/s/77711) | CC BY 3.0 |

Corrupted versions are generated with known damage by `make_corrupted.py` (one function per module); the clean
reference, the damage alone and its parameters are stored next to each corrupted file, so every metric in
`tools/evaluate.py` is computed against ground truth.
