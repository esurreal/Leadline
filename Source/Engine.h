#pragma once
// Leadline DSP engine (Nord Lead-style arp synth). Pure C++17, no JUCE dependency.
#include "Params.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rev {

constexpr float kPi = 3.14159265358979323846f;
constexpr int kMaxVoices = 16;
constexpr int kBlock = 16;

inline float fastTanh(float x) {
  if (x > 3.f) return 1.f;
  if (x < -3.f) return -1.f;
  const float x2 = x * x;
  return x * (27.f + x2) / (27.f + 9.f * x2);
}

struct Rng {
  uint32_t s = 22222u;
  float next() { s = s * 1664525u + 1013904223u; return (float)(s >> 8) * (1.0f / 8388608.0f) * 2.0f - 1.0f; }
};

inline float polyBlep(float t, float dt) {
  if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
  if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
  return 0.f;
}

// wave: 0 saw, 1 pulse, 2 triangle, 3 sine. `offset` is a phase offset in cycles (used for FM).
struct Osc {
  float phase = 0.f;
  float tick(int wave, float freq, float sr, float pw, bool& wrapped, float offset = 0.f) {
    const float dt = std::min(freq / sr, 0.45f);
    phase += dt;
    wrapped = false;
    if (phase >= 1.f) { phase -= 1.f; wrapped = true; }
    float t = phase + offset;
    t -= std::floor(t);
    switch (wave) {
      case 0: return 2.f * t - 1.f - polyBlep(t, dt);
      case 1: {
        float v = t < pw ? 1.f : -1.f;
        v += polyBlep(t, dt);
        float t2 = t + 1.f - pw; if (t2 >= 1.f) t2 -= 1.f;
        v -= polyBlep(t2, dt);
        return v;
      }
      case 2: return 1.f - 4.f * std::fabs(t - 0.5f);
      default: return std::sin(2.f * kPi * t);
    }
  }
};

struct Env {
  enum Stage { Idle, Attack, Decay, Sustain, Release };
  Stage st = Idle;
  float level = 0.f, cA = 0.f, cD = 0.f, cR = 0.f, sus = 0.f;
  static float coef(float tc, float sr) { return 1.f - std::exp(-1.f / (std::max(tc, 0.0004f) * sr)); }
  void set(float a, float d, float s, float r, float sr) { cA = coef(a / 1.8f, sr); cD = coef(d / 4.6f, sr); cR = coef(r / 4.6f, sr); sus = s; }
  void gateOn() { st = Attack; }
  void gateOff() { if (st != Idle) st = Release; }
  float tick() {
    switch (st) {
      case Attack:  level += (1.2f - level) * cA; if (level >= 1.f) { level = 1.f; st = Decay; } break;
      case Decay:   level += (sus - level) * cD;  if (std::fabs(level - sus) < 1e-4f) st = Sustain; break;
      case Sustain: level = sus; break;
      case Release: level -= level * cR; if (level < 1e-4f) { level = 0.f; st = Idle; } break;
      default: break;
    }
    return level;
  }
};

// Zero-delay-feedback 4-pole ladder (24 dB low-pass).
struct Ladder {
  float z[4] = {0, 0, 0, 0};
  void reset() { z[0] = z[1] = z[2] = z[3] = 0.f; }
  float process(float in, float G, float k, float pre) {
    const float om = 1.f - G, G2 = G * G, G3 = G2 * G, G4 = G3 * G;
    const float S = G3 * om * z[0] + G2 * om * z[1] + G * om * z[2] + om * z[3];
    const float yEst = (G4 * in * pre + S) / (1.f + k * G4);
    float x = fastTanh(in * pre - k * yEst);
    for (int i = 0; i < 4; ++i) { const float v = (x - z[i]) * G; const float y = v + z[i]; z[i] = y + v; x = y; }
    return x;
  }
};

// State-variable filter (12 dB): modes 0 LP, 1 BP, 2 HP, 3 Notch.
struct Svf {
  float s1 = 0.f, s2 = 0.f;
  void reset() { s1 = s2 = 0.f; }
  float process(float x, float g, float k, int mode) {
    const float hp = (x - (k + g) * s1 - s2) / (1.f + g * (k + g));
    const float bp = g * hp + s1; s1 = g * hp + bp;
    const float lp = g * bp + s2; s2 = g * bp + lp;
    switch (mode) { case 0: return lp; case 1: return bp * k; case 2: return hp; default: return lp + hp; }
  }
};

struct Chorus {
  std::vector<float> bl, br; int w = 0; float ph = 0.f, sr = 44100.f;
  void prepare(float s) { sr = s; const int n = (int)(s * 0.06f) + 8; bl.assign(n, 0.f); br.assign(n, 0.f); w = 0; }
  float read(const std::vector<float>& b, float d) const {
    const int n = (int)b.size();
    float pos = (float)w - d; while (pos < 0.f) pos += (float)n;
    const int i0 = (int)pos; const float f = pos - (float)i0;
    return b[i0 % n] * (1.f - f) + b[(i0 + 1) % n] * f;
  }
  void process(float& l, float& r, float rate, float depth, float mix) {
    bl[w] = l; br[w] = r;
    ph += rate / sr; if (ph >= 1.f) ph -= 1.f;
    const float dl = sr * (0.011f + 0.004f * depth * std::sin(2.f * kPi * ph));
    const float dr = sr * (0.011f + 0.004f * depth * std::sin(2.f * kPi * (ph + 0.5f)));
    const float wl = read(bl, dl), wr = read(br, dr);
    l = l * (1.f - 0.4f * mix) + wl * mix * 0.8f;
    r = r * (1.f - 0.4f * mix) + wr * mix * 0.8f;
    if (++w >= (int)bl.size()) w = 0;
  }
};

struct Delay {
  std::vector<float> bl, br; int w = 0; float sr = 44100.f, dt = 0.3f, lpL = 0.f, lpR = 0.f;
  void prepare(float s) { sr = s; const int n = (int)(s * 2.f) + 8; bl.assign(n, 0.f); br.assign(n, 0.f); w = 0; dt = 0.3f; lpL = lpR = 0.f; }
  float read(const std::vector<float>& b, float d) const {
    const int n = (int)b.size();
    float pos = (float)w - d; while (pos < 0.f) pos += (float)n;
    const int i0 = (int)pos; const float f = pos - (float)i0;
    return b[i0 % n] * (1.f - f) + b[(i0 + 1) % n] * f;
  }
  void process(float& l, float& r, float time, float fb, float mix) {
    dt += (time - dt) * 0.0006f;
    const float d = std::max(2.f, dt * sr);
    const float dl = read(bl, d), dr = read(br, d);
    lpL += (dl - lpL) * 0.5f; lpR += (dr - lpR) * 0.5f;
    bl[w] = l + lpR * fb;
    br[w] = r + lpL * fb;
    l += dl * mix; r += dr * mix;
    if (++w >= (int)bl.size()) w = 0;
  }
};

struct Reverb {
  struct Comb {
    std::vector<float> b; int i = 0; float store = 0.f;
    void init(int n) { b.assign(n, 0.f); i = 0; store = 0.f; }
    float process(float in, float damp, float fb) {
      const float o = b[i]; store = o * (1.f - damp) + store * damp; b[i] = in + store * fb;
      if (++i >= (int)b.size()) i = 0;
      return o;
    }
  };
  struct Allpass {
    std::vector<float> b; int i = 0;
    void init(int n) { b.assign(n, 0.f); i = 0; }
    float process(float in) { const float bo = b[i]; const float o = -in + bo; b[i] = in + bo * 0.5f; if (++i >= (int)b.size()) i = 0; return o; }
  };
  Comb cl[8], cr[8]; Allpass al[4], ar[4];
  void prepare(float sr) {
    static const int ct[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
    static const int at[4] = {556, 441, 341, 225};
    const float sc = sr / 44100.f;
    for (int i = 0; i < 8; ++i) { cl[i].init((int)(ct[i] * sc)); cr[i].init((int)((ct[i] + 23) * sc)); }
    for (int i = 0; i < 4; ++i) { al[i].init((int)(at[i] * sc)); ar[i].init((int)((at[i] + 23) * sc)); }
  }
  void process(float& l, float& r, float size, float damp, float mix) {
    const float in = (l + r) * 0.015f;
    const float fb = size * 0.28f + 0.7f, d = damp * 0.4f;
    float sl = 0.f, sr_ = 0.f;
    for (int i = 0; i < 8; ++i) { sl += cl[i].process(in, d, fb); sr_ += cr[i].process(in, d, fb); }
    for (int i = 0; i < 4; ++i) { sl = al[i].process(sl); sr_ = ar[i].process(sr_); }
    l = l * (1.f - 0.3f * mix) + sl * 3.f * mix;
    r = r * (1.f - 0.3f * mix) + sr_ * 3.f * mix;
  }
};

struct Held { int note = 0; float vel = 0.f; };
template <int N> struct HeldList {
  std::array<Held, N> a; int n = 0;
  void remove(int note) { for (int i = 0; i < n; ++i) if (a[i].note == note) { for (int j = i; j < n - 1; ++j) a[j] = a[j + 1]; --n; return; } }
  void add(int note, float vel) { remove(note); if (n < N) a[n++] = {note, vel}; else { for (int j = 0; j < N - 1; ++j) a[j] = a[j + 1]; a[N - 1] = {note, vel}; } }
  bool contains(int note) const { for (int i = 0; i < n; ++i) if (a[i].note == note) return true; return false; }
  void clear() { n = 0; }
};

struct Voice {
  bool active = false, gate = false;
  int note = 60; float vel = 0.f; uint64_t age = 0;
  float noteCur = 60.f, noteTgt = 60.f, detune = 0.f, pan = 0.5f, pitchOff = 0.f, driftP = 0.f, driftC = 0.f;
  Osc o1, o2, sub; Ladder lad; Svf svf;
  Env amp, menv;
};

class Synth {
public:
  void prepare(double sampleRate) {
    sr = (float)sampleRate;
    chorus.prepare(sr); delay.prepare(sr); reverb.prepare(sr);
    for (auto& v : voices) v = Voice();
    for (int i = 0; i < numParams; ++i) pv[i] = paramTable()[i].def;
    phys.clear(); arpHeld.clear(); stack.clear(); sustained.clear();
    songPos = 0.0; arpActive = false; arpLastIdx = -1; arpCurCount = 0; arpNoteCounter = 0; arpWasOn = false;
    lfoPhase = 0.f; lfoPrev = 0.f; lfoSH = 0.f; lfoVal = 0.f;
    for (int i = 0; i < numParams; ++i) rng.s += (uint32_t)i * 7919u;
  }

  void setParams(const float* values) {
    for (int i = 0; i < numParams; ++i) pv[i] = values[i];
    for (auto& v : voices) {
      v.amp.set(p(aA), p(aD), p(aS), p(aR), sr);
      v.menv.set(p(mA), p(mD), p(mS), p(mR), sr);
    }
  }
  void setBpm(double b) { bpm = (float)std::max(20.0, std::min(400.0, b)); }
  // Call once per audio block. When the host is playing, the arp/LFO/delay lock to its beat position.
  void setTransport(bool playing, double ppqAtBlockStart) { if (playing) songPos = ppqAtBlockStart; }
  void setModWheel(float v) { modWheel = v; }
  void setPitchBend(float v) { bend = v; }

  void noteOn(int note, float vel) {
    sustained.remove(note);
    const int before = phys.n;
    phys.add(note, vel);
    if (p(arpOn) > 0.5f) {
      if (p(arpHold) > 0.5f && before == 0) arpHeld.clear();
      arpHeld.add(note, vel);
    } else voiceNoteOn(note, vel);
  }
  void noteOff(int note) {
    if (sustainDown) { if (phys.contains(note)) sustained.add(note, 0.f); return; }
    physOff(note);
  }
  void setSustain(bool down) {
    sustainDown = down;
    if (!down) { HeldList<32> tmp = sustained; sustained.clear(); for (int i = 0; i < tmp.n; ++i) physOff(tmp.a[i].note); }
  }
  void allNotesOff() {
    phys.clear(); stack.clear(); sustained.clear(); arpHeld.clear(); arpCurCount = 0; arpActive = false;
    for (auto& v : voices) if (v.active) releaseVoice(v);
  }

  void render(float* L, float* R, int n) {
    int pos = 0;
    while (pos < n) { const int c = std::min(kBlock, n - pos); renderBlock(L + pos, R + pos, c); pos += c; }
  }

private:
  float p(int id) const { return pv[id]; }
  static float lerpTable(const float* t, int n, float idx) { return t[std::max(0, std::min(n - 1, (int)idx))]; }

  // ---------- voices
  void releaseVoice(Voice& v) { v.gate = false; v.amp.gateOff(); v.menv.gateOff(); }

  void startVoice(int idx, int note, float vel, float detune, float pan, bool legato, bool randPhase) {
    Voice& v = voices[idx];
    if (!(legato && v.active && v.gate)) {
      const bool wasActive = v.active;
      v.noteCur = (p(glide) > 0.001f && lastNote >= 0) ? (float)lastNote : (float)note;
      v.pitchOff = rng.next() * p(slop) * 0.08f;
      if (!wasActive) {
        v.o1.phase = randPhase ? rng.next() * 0.5f + 0.5f : 0.f;
        v.o2.phase = randPhase ? rng.next() * 0.5f + 0.5f : 0.f;
        v.sub.phase = 0.f; v.lad.reset(); v.svf.reset();
      }
      v.amp.gateOn(); v.menv.gateOn();
    }
    v.note = note; v.noteTgt = (float)note; v.vel = vel; v.detune = detune; v.pan = pan;
    v.gate = true; v.active = true; v.age = ++ageCounter;
  }

  int allocVoice(int note) {
    for (int i = 0; i < kMaxVoices; ++i) if (voices[i].active && voices[i].gate && voices[i].note == note) return i;
    for (int i = 0; i < kMaxVoices; ++i) if (!voices[i].active) return i;
    int best = -1; uint64_t bestAge = ~0ull;
    for (int i = 0; i < kMaxVoices; ++i) if (!voices[i].gate && voices[i].age < bestAge) { bestAge = voices[i].age; best = i; }
    if (best >= 0) return best;
    for (int i = 0; i < kMaxVoices; ++i) if (voices[i].age < bestAge) { bestAge = voices[i].age; best = i; }
    return best;
  }

  int uniCount() const { const int m = (int)p(voiceMode); return m == 1 ? 1 : (m == 2 ? std::max(2, std::min(8, (int)p(uniVoices))) : 0); }

  void voiceNoteOn(int note, float vel) {
    const int mode = (int)p(voiceMode);
    if (mode == 0) {
      startVoice(allocVoice(note), note, vel, 0.f, 0.5f + rng.next() * 0.08f, false, false);
    } else {
      stack.add(note, vel);
      const int n = uniCount();
      const bool legato = voices[0].active && voices[0].gate;
      for (int i = 0; i < n; ++i) {
        const float u = n > 1 ? ((float)i / (float)(n - 1) - 0.5f) * 2.f : 0.f;
        startVoice(i, note, vel, u * p(uniDetune) * 0.35f, 0.5f + u * 0.4f, legato, n > 1);
      }
      for (int i = n; i < kMaxVoices; ++i) if (voices[i].active && voices[i].gate) releaseVoice(voices[i]);
    }
    lastNote = note;
  }

  void voiceNoteOff(int note) {
    const int mode = (int)p(voiceMode);
    if (mode == 0) {
      for (auto& v : voices) if (v.active && v.gate && v.note == note) releaseVoice(v);
    } else {
      stack.remove(note);
      const int n = uniCount();
      if (stack.n > 0) {
        const Held h = stack.a[stack.n - 1];
        for (int i = 0; i < n; ++i) if (voices[i].active) { voices[i].noteTgt = (float)h.note; voices[i].note = h.note; }
        lastNote = h.note;
      } else {
        for (auto& v : voices) if (v.active && v.gate) releaseVoice(v);
      }
    }
  }

  void physOff(int note) {
    phys.remove(note);
    if (p(arpOn) > 0.5f) { if (p(arpHold) < 0.5f) arpHeld.remove(note); }
    else voiceNoteOff(note);
  }

  // ---------- arpeggiator
  void releaseArpNotes() { for (int i = 0; i < arpCurCount; ++i) voiceNoteOff(arpCur[i]); arpCurCount = 0; }

  int buildSeq(int* seq, int mode) {
    const int octs = std::max(1, std::min(4, (int)p(arpOct)));
    int base[32]; const int nb = arpHeld.n;
    for (int i = 0; i < nb; ++i) base[i] = arpHeld.a[i].note;
    if (mode != 5) std::sort(base, base + nb);
    int n = 0;
    for (int o = 0; o < octs; ++o) for (int i = 0; i < nb && n < 128; ++i) seq[n++] = base[i] + 12 * o;
    if (mode == 1) std::reverse(seq, seq + n);
    else if (mode == 2 && n > 2) { for (int i = n - 2; i >= 1 && n < 128; --i) seq[n++] = seq[i]; }
    else if (mode == 3 && n > 2) { std::reverse(seq, seq + n); const int m = n; for (int i = m - 2; i >= 1 && n < 128; --i) seq[n++] = seq[i]; }
    else if (mode == 7 || mode == 8) {
      int tmp[128]; int lo = 0, hi = n - 1, k = 0;
      while (lo <= hi) { tmp[k++] = seq[lo++]; if (lo <= hi) tmp[k++] = seq[hi--]; }
      if (mode == 8) std::reverse(tmp, tmp + k);
      for (int i = 0; i < k; ++i) seq[i] = tmp[i];
    }
    return n;
  }

  void arpStep(long long idx) {
    static const unsigned char pats[8][16] = {
      {1,1,1,1, 1,1,1,1, 1,1,1,1, 1,1,1,1},   // Straight
      {2,1,1,1, 2,1,1,1, 2,1,1,1, 2,1,1,1},   // Accent
      {1,0,1,0, 1,0,1,0, 1,0,1,0, 1,0,1,0},   // Pulse
      {1,1,0,1, 1,1,0,1, 1,1,0,1, 1,1,0,1},   // Gallop
      {2,0,0,1, 0,0,2,0, 1,0,0,1, 0,0,2,0},   // Tresillo
      {1,0,2,1, 0,1,0,1, 1,0,2,1, 0,1,0,1},   // Syncopated
      {2,1,1,0, 2,1,1,0, 2,1,1,0, 2,1,1,0},   // Roll
      {2,0,0,0, 1,0,0,0, 2,0,0,0, 1,0,1,0}};  // Sparse
    releaseArpNotes();
    const int pat = std::max(0, std::min(7, (int)p(arpPattern)));
    const int pv_ = pats[pat][(int)(((idx % 16) + 16) % 16)];
    if (pv_ == 0 || arpHeld.n == 0) return;
    const int mode = (int)p(arpMode);
    const float baseVel = arpHeld.a[arpHeld.n - 1].vel;
    const float vel = std::min(1.f, pv_ == 2 ? baseVel * 1.25f : baseVel * 0.8f);
    const int octs = std::max(1, std::min(4, (int)p(arpOct)));
    if (mode == 6) {  // chord
      const int shift = (arpNoteCounter % octs) * 12;
      for (int i = 0; i < arpHeld.n && arpCurCount < 16; ++i) {
        arpCur[arpCurCount++] = arpHeld.a[i].note + shift;
        voiceNoteOn(arpHeld.a[i].note + shift, vel);
      }
    } else {
      int seq[128]; const int n = buildSeq(seq, mode);
      if (n == 0) return;
      const int i = (mode == 4) ? (int)((rng.next() * 0.5f + 0.5f) * (float)n) % n : arpNoteCounter % n;
      arpCur[0] = seq[i]; arpCurCount = 1;
      voiceNoteOn(seq[i], vel);
    }
    ++arpNoteCounter;
  }

  void arpTick() {
    const bool on = p(arpOn) > 0.5f;
    if (on != arpWasOn) {
      arpWasOn = on;
      stack.clear();
      for (auto& v : voices) if (v.active && v.gate) releaseVoice(v);
      arpCurCount = 0; arpActive = false;
      if (on) { arpHeld.clear(); for (int i = 0; i < phys.n; ++i) arpHeld.add(phys.a[i].note, phys.a[i].vel); }
      else { arpHeld.clear(); for (int i = 0; i < phys.n; ++i) voiceNoteOn(phys.a[i].note, phys.a[i].vel); }
    }
    if (!on) return;

    if (p(arpHold) < 0.5f) {   // hold released: drop latched notes that are no longer physically down
      for (int i = arpHeld.n - 1; i >= 0; --i) if (!phys.contains(arpHeld.a[i].note)) arpHeld.remove(arpHeld.a[i].note);
    }
    if (arpHeld.n == 0) { releaseArpNotes(); arpActive = false; return; }

    static const float beats[8] = {1.f, 0.75f, 0.5f, 1.f / 3.f, 0.375f, 0.25f, 1.f / 6.f, 0.125f};
    const float stepBeats = beats[std::max(0, std::min(7, (int)p(arpRate)))];
    const float sw = p(arpSwing);
    const double pos = songPos / (double)stepBeats;             // position in steps
    const double pair = std::floor(pos / 2.0);
    const double f = pos - 2.0 * pair;
    const bool odd = f >= 1.0 + (double)sw;
    const long long idx = (long long)pair * 2 + (odd ? 1 : 0);
    const double start = odd ? 2.0 * pair + 1.0 + sw : 2.0 * pair;
    const double end = odd ? 2.0 * pair + 2.0 : 2.0 * pair + 1.0 + sw;

    if (!arpActive) { arpActive = true; arpLastIdx = idx; arpNoteCounter = 0; return; }   // start on the next grid step
    if (idx != arpLastIdx) { arpLastIdx = idx; arpStep(idx); }
    else if (arpCurCount > 0) {
      const double frac = (pos - start) / std::max(1e-6, end - start);
      if (frac >= (double)p(arpGate)) releaseArpNotes();
    }
  }

  // ---------- rendering
  void renderBlock(float* L, float* R, int c) {
    arpTick();

    // LFO
    {
      static const float lfoBeats[11] = {16.f, 8.f, 4.f, 2.f, 1.f, 0.5f, 0.25f, 2.f / 3.f, 1.f / 3.f, 1.5f, 0.75f};
      if (p(lfoSync) > 0.5f) {
        const double b = lfoBeats[std::max(0, std::min(10, (int)p(lfoDiv)))];
        const double ph = songPos / b; lfoPhase = (float)(ph - std::floor(ph));
      } else {
        lfoPhase += p(lfoRate) * (float)c / sr; lfoPhase -= std::floor(lfoPhase);
      }
      if (lfoPhase < lfoPrev) lfoSH = rng.next();
      lfoPrev = lfoPhase;
      const float ph = lfoPhase;
      switch ((int)p(lfoWave)) {
        case 0: lfoVal = std::sin(2.f * kPi * ph); break;
        case 1: lfoVal = 4.f * std::fabs(ph - 0.5f) - 1.f; break;
        case 2: lfoVal = 2.f * ph - 1.f; break;
        case 3: lfoVal = ph < 0.5f ? 1.f : -1.f; break;
        default: lfoVal = lfoSH; break;
      }
    }

    float mixL[kBlock] = {0}, mixR[kBlock] = {0};
    for (auto& v : voices) if (v.active) renderVoice(v, c, mixL, mixR);

    // effects
    static const float dlyBeats[8] = {2.f, 1.5f, 1.f, 0.75f, 0.5f, 1.f / 3.f, 0.375f, 0.25f};
    const float dTime = p(dlSync) > 0.5f
      ? std::min(1.9f, dlyBeats[std::max(0, std::min(7, (int)p(dlDiv)))] * 60.f / bpm)
      : p(dlTime);
    const float vol = p(volume) * 1.6f;
    for (int i = 0; i < c; ++i) {
      float l = mixL[i], r = mixR[i];
      if (p(chMix) > 0.001f) chorus.process(l, r, p(chRate), p(chDepth), p(chMix));
      if (p(dlMix) > 0.001f) delay.process(l, r, dTime, p(dlFb), p(dlMix));
      if (p(rvMix) > 0.001f) reverb.process(l, r, p(rvSize), p(rvDamp), p(rvMix));
      L[i] = fastTanh(l * vol); R[i] = fastTanh(r * vol);
    }
    songPos += (double)c * (double)bpm / (60.0 * (double)sr);
  }

  void renderVoice(Voice& v, int c, float* mixL, float* mixR) {
    const float gt = p(glide);
    v.noteCur += (v.noteTgt - v.noteCur) * (gt > 0.001f ? 1.f - std::exp(-(float)c / (gt * 0.25f * sr)) : 1.f);
    v.driftP = 0.998f * v.driftP + 0.01f * rng.next();
    v.driftC = 0.998f * v.driftC + 0.01f * rng.next();

    const float me = v.menv.level, slopAmt = p(slop), lfo = lfoVal;
    const float lp = p(lfoPitch);
    const float semis = v.noteCur + v.detune + bend * p(bendRange) + v.pitchOff + v.driftP * slopAmt * 1.2f
                      + lfo * lp * lp * 12.f + p(wheelVib) * modWheel * lfo * 0.5f;
    const float s1 = semis + p(o1Semi) + p(o1Fine) / 100.f;
    const float s2 = semis + p(o2Semi) + p(o2Fine) / 100.f + p(menvPitch) * 24.f * me;
    const float nyq = sr * 0.45f;
    const float f1 = std::min(nyq, 440.f * std::exp2((s1 - 69.f) / 12.f));
    const float f2 = std::min(nyq, 440.f * std::exp2((s2 - 69.f) / 12.f));
    const float pwMod = p(menvPw) * 0.45f * me + lfo * p(lfoPw) * 0.45f;
    const float pw1 = std::max(0.05f, std::min(0.95f, p(o1Pw) + pwMod));
    const float pw2 = std::max(0.05f, std::min(0.95f, p(o2Pw) + pwMod));
    const int w1 = (int)p(o1Wave), w2 = (int)p(o2Wave), modMode = (int)p(o2Mod);
    const float fmAmt = std::max(0.f, std::min(1.5f, p(o2Fm) + p(menvFm) * me + lfo * p(lfoFm) * 0.5f));
    const float l1 = p(o1Level), l2 = p(o2Level), lsub = p(subLevel);

    const int ftype = (int)p(fMode);
    const float oct = p(menvFilter) * 5.f * me + p(keyTrack) * (v.noteCur - 60.f) / 12.f
                    + lfo * p(lfoFilter) * 4.f + p(wheelCut) * modWheel * 3.f + v.driftC * slopAmt;
    const float fc = std::max(20.f, std::min(std::min(20000.f, sr * 0.45f), p(cutoff) * std::exp2(oct)));
    const float g = std::tan(kPi * fc / sr);
    const float G = g / (1.f + g);
    const float resAmt = p(res);
    const float kLad = resAmt * 4.05f;
    const float kSvf = 2.f - 1.96f * resAmt;
    const float drv = 1.f + p(drive) * 4.f;
    const float preLad = drv * (1.f + 0.4f * kLad);

    const float velGain = 0.3f + 0.7f * v.vel;
    const float ampLfo = 1.f - p(lfoAmp) * 0.5f * (1.f + lfo);
    const float panL = std::cos(v.pan * kPi * 0.5f), panR = std::sin(v.pan * kPi * 0.5f);

    for (int i = 0; i < c; ++i) {
      bool wrapped = false, dummy = false;
      float a, b;
      if (w2 == 4) {                                    // noise as osc 2
        a = v.o1.tick(w1, f1, sr, pw1, wrapped); b = rng.next();
      } else if (modMode == 2) {                        // FM: osc 2 modulates osc 1
        b = v.o2.tick(w2, f2, sr, pw2, dummy);
        a = v.o1.tick(w1, f1, sr, pw1, wrapped, fmAmt * b);
      } else {
        a = v.o1.tick(w1, f1, sr, pw1, wrapped);
        if (modMode == 1 && wrapped) v.o2.phase = 0.f;  // hard sync
        b = v.o2.tick(w2, f2, sr, pw2, dummy);
      }
      float s = a * l1 + b * l2;
      if (lsub > 0.001f) s += v.sub.tick(1, f1 * 0.5f, sr, 0.5f, dummy) * lsub;
      if (ftype == 0) s = v.lad.process(s * 0.5f, G, kLad, preLad);
      else s = fastTanh(v.svf.process(fastTanh(s * 0.5f * drv), g, kSvf, ftype - 1));
      v.menv.tick();
      const float e = v.amp.tick();
      s *= e * velGain * ampLfo * 0.5f;
      mixL[i] += s * panL; mixR[i] += s * panR;
    }
    if (v.amp.st == Env::Idle && !v.gate) { v.active = false; v.lad.reset(); v.svf.reset(); }
  }

  // ---------- state
  float sr = 44100.f, bpm = 120.f, modWheel = 0.f, bend = 0.f;
  float pv[numParams] = {0};
  Voice voices[kMaxVoices];
  Rng rng;
  uint64_t ageCounter = 0;
  int lastNote = -1;
  HeldList<32> phys, arpHeld, sustained;
  HeldList<16> stack;
  bool sustainDown = false;
  double songPos = 0.0;
  float lfoPhase = 0.f, lfoPrev = 0.f, lfoSH = 0.f, lfoVal = 0.f;
  bool arpActive = false, arpWasOn = false;
  long long arpLastIdx = -1; int arpNoteCounter = 0; int arpCur[16] = {0}; int arpCurCount = 0;
  Chorus chorus; Delay delay; Reverb reverb;
};

} // namespace rev
