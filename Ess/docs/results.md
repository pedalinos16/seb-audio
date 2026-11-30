# Ess — measured results

## Unit tests (ess_tests)
```
T1 null: -600.0 dB
fs 44100 amp 0.50: reduction 12.00 dB (expect 12.0)
fs 44100 amp 0.20: reduction 5.99 dB (expect 6.0)
fs 44100 amp 0.05: reduction 0.00 dB (expect 0.0)
fs 48000 amp 0.50: reduction 12.00 dB (expect 12.0)
fs 48000 amp 0.20: reduction 5.98 dB (expect 6.0)
fs 48000 amp 0.05: reduction -0.00 dB (expect 0.0)
fs 96000 amp 0.50: reduction 12.00 dB (expect 12.0)
fs 96000 amp 0.20: reduction 5.97 dB (expect 6.0)
fs 96000 amp 0.05: reduction -0.00 dB (expect 0.0)
lookahead 5 ms: gain in 2 ms before onset -13.69 dB, max diff before onset 8.00e-02
lookahead 0 ms: gain in 2 ms before onset 0.00 dB, max diff before onset 0.00e+00
split null fs 44100: latency 750, residual -320.8 dB
split null fs 48000: latency 816, residual -320.0 dB
split null fs 96000: latency 1632, residual -320.0 dB
split: 400 Hz -0.000 dB, 8 kHz -12.00 dB
os 1x wide: latency 720 samples (15.00 ms), null -600.0 dB
os 1x split: latency 816 samples (17.00 ms), null -324.3 dB
os 2x wide: latency 789 samples (16.44 ms), null -95.0 dB
os 2x split: latency 885 samples (18.44 ms), null -95.0 dB
os 4x wide: latency 796 samples (16.58 ms), null -94.5 dB
os 4x split: latency 892 samples (18.58 ms), null -94.5 dB
link 100%: L reduced 12.00 dB, R reduced 12.00 dB
link 0%: L reduced 12.00 dB, R reduced 0.00 dB
Mid-only: side sibilant reduced -0.00 dB, mid sibilant reduced 11.82 dB
Side-only: side sibilant reduced 11.82 dB, mid sibilant reduced -0.00 dB
delta+wet null (wide): -322.5 dB
delta+wet null (split): -322.5 dB
Single Vocal fs 44100 (latency 1102): sibilants -12.00 dB, voiced -0.018 dB (worst segment 0.028 dB)
  Allround same settings: sibilants -12.00 dB, voiced -9.582 dB
Single Vocal fs 48000 (latency 1200): sibilants -12.00 dB, voiced -0.020 dB (worst segment 0.034 dB)
  Allround same settings: sibilants -12.00 dB, voiced -9.865 dB
Single Vocal fs 96000 (latency 2400): sibilants -12.00 dB, voiced -0.015 dB (worst segment 0.022 dB)
  Allround same settings: sibilants -12.00 dB, voiced -9.899 dB
bright voiced: Single Vocal reduces 0.02 dB, Allround reduces 12.01 dB
All tests passed (192059 assertions in 16 test cases)
```

## Real speech (tools/speech_report.py, LibriSpeech CC BY 4.0 via github.com/librosa/data)
```
198-209-0000.hq.ogg: 157 sibilant frames, median reduction 7.41 dB; 323 vowel frames, median 0.00 dB, 95th pct 0.04 dB
3436-172162-0000.hq.ogg: 103 sibilant frames, median reduction 8.88 dB; 15 vowel frames, median 0.00 dB, 95th pct 0.08 dB
5703-47212-0000.hq.ogg: 32 sibilant frames, median reduction 6.84 dB; 7 vowel frames, median -0.00 dB, 95th pct 0.36 dB
ALL (vocal, thr -30.0 dB): sibilant median 8.13 dB (n=292), vowel median 0.00 dB, vowel 95th pct 0.05 dB (n=345)
198-209-0000.hq.ogg: 157 sibilant frames, median reduction 11.97 dB; 323 vowel frames, median 0.00 dB, 95th pct 0.21 dB
3436-172162-0000.hq.ogg: 103 sibilant frames, median reduction 11.97 dB; 15 vowel frames, median 0.00 dB, 95th pct 0.23 dB
5703-47212-0000.hq.ogg: 32 sibilant frames, median reduction 11.98 dB; 7 vowel frames, median 0.00 dB, 95th pct 1.64 dB
ALL (vocal, thr -40.0 dB): sibilant median 11.97 dB (n=292), vowel median 0.00 dB, vowel 95th pct 0.22 dB (n=345)
198-209-0000.hq.ogg: 157 sibilant frames, median reduction 7.51 dB; 323 vowel frames, median 1.47 dB, 95th pct 7.73 dB
3436-172162-0000.hq.ogg: 103 sibilant frames, median reduction 8.99 dB; 15 vowel frames, median 0.00 dB, 95th pct 0.66 dB
5703-47212-0000.hq.ogg: 32 sibilant frames, median reduction 8.24 dB; 7 vowel frames, median 0.00 dB, 95th pct 3.19 dB
ALL (allround, thr -30.0 dB): sibilant median 8.39 dB (n=292), vowel median 1.29 dB, vowel 95th pct 7.67 dB (n=345)
198-209-0000.hq.ogg: 157 sibilant frames, median reduction 11.98 dB; 323 vowel frames, median 8.67 dB, 95th pct 12.00 dB
3436-172162-0000.hq.ogg: 103 sibilant frames, median reduction 12.00 dB; 15 vowel frames, median 2.34 dB, 95th pct 7.16 dB
5703-47212-0000.hq.ogg: 32 sibilant frames, median reduction 12.00 dB; 7 vowel frames, median 4.81 dB, 95th pct 9.62 dB
ALL (allround, thr -40.0 dB): sibilant median 11.99 dB (n=292), vowel median 8.20 dB, vowel 95th pct 12.00 dB (n=345)
```

## Latency and CPU (tools/ess_bench.cpp, Linux x86-64 container)
```
Latency @48 kHz (samples / ms):
lookahead          wide 1x     wide 2x     wide 4x    split 1x    split 2x    split 4x
allr      0 ms   720/15.00   789/16.44   796/16.58   816/17.00   885/18.44   892/18.58 
allr      2 ms   720/15.00   789/16.44   796/16.58   816/17.00   885/18.44   892/18.58 
allr      5 ms   720/15.00   789/16.44   796/16.58   816/17.00   885/18.44   892/18.58 
allr     10 ms   720/15.00   789/16.44   796/16.58   816/17.00   885/18.44   892/18.58 
allr     15 ms   720/15.00   789/16.44   796/16.58   816/17.00   885/18.44   892/18.58 
vocal     0 ms  1200/25.00  1269/26.44  1276/26.58  1296/27.00  1365/28.44  1372/28.58 
vocal     2 ms  1200/25.00  1269/26.44  1276/26.58  1296/27.00  1365/28.44  1372/28.58 
vocal     5 ms  1200/25.00  1269/26.44  1276/26.58  1296/27.00  1365/28.44  1372/28.58 
vocal    10 ms  1200/25.00  1269/26.44  1276/26.58  1296/27.00  1365/28.44  1372/28.58 
vocal    15 ms  1200/25.00  1269/26.44  1276/26.58  1296/27.00  1365/28.44  1372/28.58 

CPU @48 kHz stereo (% of one core):
  Allround     wide 1x  : 1.22 %
  Allround     wide 2x  : 3.59 %
  Allround     wide 4x  : 4.57 %
  Allround     split 1x : 2.14 %
  Allround     split 2x : 4.40 %
  Allround     split 4x : 6.93 %
  Single Vocal wide 1x  : 2.93 %
  Single Vocal wide 2x  : 5.95 %
  Single Vocal wide 4x  : 7.94 %
  Single Vocal split 1x : 3.98 %
  Single Vocal split 2x : 7.39 %
  Single Vocal split 4x : 8.47 %
```

With Lookahead enabled the latency is constant (15 ms, +10 ms Single-Vocal analysis alignment, + split/oversampling); the Lookahead knob only moves the detection timing. Lookahead disabled = 0 latency (wide band, no oversampling forced).
