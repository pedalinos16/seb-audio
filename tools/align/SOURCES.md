# Align test corpus — sources and licences

Only permissively licensed recordings; the audio is **not** stored in the repository. `fetch_align_corpus.py` downloads it
into `tools/align/corpus/` (ignored by git).

| corpus name | recording | author / corpus | licence |
|---|---|---|---|
| libri_f1, libri_m1, libri_f2 | LibriSpeech utterances 198-209-0000, 3436-172162-0000, 5703-47212-0000 (via github.com/librosa/data) | LibriVox volunteers; V. Panayotov, G. Chen, D. Povey, S. Khudanpur, "LibriSpeech: an ASR corpus based on public domain audio books", ICASSP 2015 | CC BY 4.0 |
| vctk_p225_NNN, vctk_p228_NNN | VCTK sentences 003, 008, 011, 016, 019, 021–024 of speakers p225 and p228 (same text, two speakers; 16 kHz copies from the sample folder of github.com/auspicious3000/autovc, MIT) | J. Yamagishi, C. Veaux, K. MacDonald, "CSTR VCTK Corpus: English Multi-speaker Corpus for CSTR Voice Cloning Toolkit (version 0.92)", University of Edinburgh, 2019 | CC BY 4.0 |

The VCTK copies are 16 kHz (band-limited to 8 kHz); they are upsampled to 48 kHz for the tests.
Test material derived from these files (warped dubs, listening examples) carries the same licence and attribution.

The singing results in Align/docs/results.md also used four 20-s a cappella excerpts from ccMixter (CC BY 3.0, below); the public `fetch_align_corpus.py` does not download them (the singing checks are skipped without them).

| ccm_singing_a | snowflake, "In Peace" (ccMixter 33628) | CC BY 3.0 |
| ccm_singing_b | SackJo22, "The Right Voice" (33699) | CC BY 3.0 |
| ccm_singing_c | admiralbob77, "Put the Needle Down" (27962) | CC BY 3.0 |
| ccm_singing_d | Loveshadow, "Dear Mr Williams" (27808) | CC BY 3.0 |
