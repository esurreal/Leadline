# Leadline

A Nord Lead-style arpeggiator synthesizer. VST3 plugin (Windows/Mac/Linux), AU (Mac) and Standalone app.
Original design, not affiliated with or endorsed by Clavia/Nord.

## Highlights
- Arpeggiator locked to the host's beat grid: 9 modes (up, down, up/down, down/up, random, as played, chord, converge, diverge),
  8 rhythm patterns with accents, swing, gate, 1-4 octaves, Hold (latch), rates from 1/4 to 1/32 including triplets and dotted
- 2 oscillators (saw, pulse, triangle, sine, noise on osc 2) with hard sync and FM, sub oscillator
- Multimode filter: 24 dB low-pass (ladder), 12 dB low-pass, band-pass, high-pass, notch, plus drive
- Mod envelope (to filter, osc 2 pitch, pulse width, FM), amp envelope, LFO with tempo sync (to pitch, filter, PW, FM, amp)
- Poly / Mono / Unison, glide, pitch bend, mod wheel, sustain pedal
- Chorus, tempo-synced ping-pong delay, reverb

## Build (Windows, via GitHub - no local tools needed)
1. Create a new GitHub repository and upload the contents of this folder.
2. If the hidden `.github` folder did not upload: Actions tab > "set up a workflow yourself", paste the contents of
   `.github/workflows/build-windows.yml`, commit.
3. Wait for the green check, then download **Leadline-Windows** from the run page.

## Build locally
```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Offline engine test: `g++ -std=c++17 -O2 Tests/lead_test.cpp -o t && ./t`
