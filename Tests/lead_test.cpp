// Offline test for the Leadline engine: arp timing on the beat grid, stability across modes, demo render.
#include "../Source/Engine.h"
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

using namespace rev;

static void writeWav(const char* path, const std::vector<float>& l, const std::vector<float>& r, int sr) {
  FILE* f = fopen(path, "wb"); uint32_t n = (uint32_t)l.size();
  uint32_t dataBytes = n * 4, riff = 36 + dataBytes, fmtLen = 16, rate = sr, byteRate = sr * 4;
  uint16_t fmt = 1, ch = 2, align = 4, bits = 16;
  fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmtLen, 4, 1, f);
  fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&byteRate, 4, 1, f);
  fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&dataBytes, 4, 1, f);
  for (uint32_t i = 0; i < n; ++i) {
    int16_t a = (int16_t)(std::max(-1.f, std::min(1.f, l[i])) * 32767), b = (int16_t)(std::max(-1.f, std::min(1.f, r[i])) * 32767);
    fwrite(&a, 2, 1, f); fwrite(&b, 2, 1, f);
  }
  fclose(f);
}

static void defaults(float* v) { for (int i = 0; i < numParams; ++i) v[i] = paramTable()[i].def; }

// Renders with the host "playing" from ppq 0 at the given tempo. Notes are pressed at sample 0.
static void run(Synth& s, std::vector<float>& L, std::vector<float>& R, int sr, double secs, double bpm,
                const std::vector<int>& notes, double offAtSec, bool hostPlaying = true) {
  const int total = (int)(sr * secs); L.assign(total, 0.f); R.assign(total, 0.f);
  s.setBpm(bpm);
  int pos = 0; const int blk = 237; bool pressed = false, released = false;
  while (pos < total) {
    const int n = std::min(blk, total - pos);
    s.setTransport(hostPlaying, (double)pos / sr * bpm / 60.0);
    if (!pressed) { for (int nt : notes) s.noteOn(nt, 0.8f); pressed = true; }
    if (!released && offAtSec >= 0 && pos >= (int)(offAtSec * sr)) { for (int nt : notes) s.noteOff(nt); released = true; }
    s.render(L.data() + pos, R.data() + pos, n); pos += n;
  }
}

static bool sane(const char* name, const std::vector<float>& l, const std::vector<float>& r, bool needSound = true) {
  double peak = 0, sum = 0; bool bad = false;
  for (size_t i = 0; i < l.size(); ++i) {
    if (!std::isfinite(l[i]) || !std::isfinite(r[i])) bad = true;
    peak = std::max(peak, (double)std::max(std::fabs(l[i]), std::fabs(r[i]))); sum += l[i] * l[i] + r[i] * r[i];
  }
  const double rms = std::sqrt(sum / (2.0 * l.size()));
  const bool ok = !bad && peak <= 1.0 && (!needSound || rms > 0.003);
  printf("%-26s peak=%.3f rms=%.4f %s\n", name, peak, rms, ok ? "ok" : "FAIL");
  return ok;
}

int main() {
  const int sr = 48000; bool ok = true; float v[numParams]; std::vector<float> L, R;

  { // 1. Timing: 1/8 notes at 120 BPM must start every 0.25 s, locked to the grid.
    Synth s; s.prepare(sr); defaults(v);
    v[arpRate] = 2; v[arpOct] = 1; v[arpGate] = 0.3f; v[dlMix] = 0; v[rvMix] = 0; v[aA] = 0.001f; v[aD] = 0.04f; v[aS] = 0; v[aR] = 0.02f;
    s.setParams(v); run(s, L, R, sr, 3.0, 120.0, {60}, -1);
    std::vector<double> onsets; const int win = sr / 1000; double prev = 0;
    for (size_t i = 0; i + win < L.size(); i += win) {
      double e = 0; for (int k = 0; k < win; ++k) e += std::fabs(L[i + k]);
      e /= win;
      if (e > 0.01 && prev <= 0.01 && (onsets.empty() || (double)i / sr - onsets.back() > 0.1)) onsets.push_back((double)i / sr);
      prev = e;
    }
    bool t = onsets.size() >= 8; double worst = 0;
    for (size_t i = 0; i < onsets.size(); ++i) { const double expect = 0.25 * (double)(i + 1); worst = std::max(worst, std::fabs(onsets[i] - expect)); }
    t = t && worst < 0.004;
    printf("%-26s onsets=%zu worstError=%.2f ms %s\n", "arp grid timing", onsets.size(), worst * 1000.0, t ? "ok" : "FAIL");
    ok &= t;
  }

  { // 2. Every arp mode x pattern combination stays finite.
    bool all = true;
    for (int mode = 0; mode < 9; ++mode) for (int pat = 0; pat < 8; ++pat) {
      Synth s; s.prepare(sr); defaults(v); v[arpMode] = (float)mode; v[arpPattern] = (float)pat; v[arpOct] = 3; v[arpSwing] = 0.3f; v[arpRate] = 3;
      s.setParams(v); run(s, L, R, sr, 1.5, 133.0, {48, 55, 60, 64}, -1);
      char nm[40]; snprintf(nm, sizeof nm, "arp mode %d pattern %d", mode, pat);
      bool good = true; for (size_t i = 0; i < L.size(); ++i) if (!std::isfinite(L[i]) || std::fabs(L[i]) > 1.f) good = false;
      all &= good;
    }
    printf("%-26s %s\n", "arp modes x patterns", all ? "ok" : "FAIL"); ok &= all;
  }

  { // 3. Filters, osc modes, LFO sync, unison with arp off.
    bool all = true;
    for (int ft = 0; ft < 5; ++ft) for (int om = 0; om < 3; ++om) {
      Synth s; s.prepare(sr); defaults(v); v[arpOn] = 0; v[fMode] = (float)ft; v[o2Mod] = (float)om; v[res] = 0.9f; v[o2Fm] = 0.8f;
      v[lfoSync] = 1; v[lfoPitch] = 0.2f; v[lfoFilter] = 0.5f; v[lfoPw] = 0.5f; v[lfoAmp] = 0.3f; v[voiceMode] = 2; v[o1Wave] = 1;
      s.setParams(v); run(s, L, R, sr, 1.2, 118.0, {52, 59, 64}, 0.8);
      char nm[40]; snprintf(nm, sizeof nm, "filter %d oscmod %d", ft, om);
      all &= sane(nm, L, R);
    }
    ok &= all;
  }

  { // 4. Hold latches the arp after keys are released; releasing hold stops it.
    Synth s; s.prepare(sr); defaults(v); v[arpHold] = 1; v[arpRate] = 5; v[dlMix] = 0; v[rvMix] = 0; s.setParams(v);
    run(s, L, R, sr, 2.0, 120.0, {60, 64, 67}, 0.4);
    double late = 0; for (size_t i = (size_t)(1.2 * sr); i < L.size(); ++i) late += std::fabs(L[i]);
    ok &= (late > 50.0); printf("%-26s lateEnergy=%.1f %s\n", "arp hold latch", late, late > 50.0 ? "ok" : "FAIL");
  }

  { // 5. Voice stealing stress, free-running (host stopped).
    Synth s; s.prepare(sr); defaults(v); v[arpOn] = 0; s.setParams(v);
    std::vector<int> many; for (int i = 0; i < 24; ++i) many.push_back(36 + i * 2);
    run(s, L, R, sr, 2.0, 120.0, many, 1.0, false); ok &= sane("24 notes, host stopped", L, R);
  }

  { // demo: Am9 arp, tresillo pattern, 118 BPM, FM bite, synced delay
    Synth s; s.prepare(sr); defaults(v);
    v[arpMode] = 2; v[arpRate] = 5; v[arpOct] = 2; v[arpPattern] = 4; v[arpGate] = 0.6f; v[arpSwing] = 0.12f;
    v[o1Wave] = 1; v[o2Mod] = 2; v[o2Fm] = 0.25f; v[menvFm] = 0.3f; v[cutoff] = 1400; v[res] = 0.35f; v[menvFilter] = 0.6f;
    v[chMix] = 0.3f; v[dlMix] = 0.3f; v[dlDiv] = 3; v[rvMix] = 0.2f;
    s.setParams(v); run(s, L, R, sr, 8.0, 118.0, {45, 52, 55, 59, 64}, 7.0);
    ok &= sane("demo render", L, R); writeWav("/home/claude/Leadline/Tests/demo_leadline.wav", L, R, sr);
  }

  printf(ok ? "ALL OK\n" : "FAILED\n");
  return ok ? 0 : 1;
}
