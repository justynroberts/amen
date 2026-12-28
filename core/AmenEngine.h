// Amen! core engine. No JUCE in here, so it can be tested headless.
//
//   Loop      a loaded break, sliced where its hits are and classified (kick / snare / hat / ghost)
//   Pattern   up to 8 bars of 16th steps, each step retriggers one slice
//   generate  rule-based DnB edit generator (anchors, fills, phrasing, rolls, reverses)
//   Engine    host-synced player that regenerates the pattern when it needs to
#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <vector>

namespace amen
{

constexpr int kMaxSlices   = 128;
constexpr int kStepsPerBar = 16;
constexpr int kMaxBars     = 8;
constexpr int kMaxSteps    = kStepsPerBar * kMaxBars;
constexpr int kTie         = -1;   // no trigger, the previous hit rings on
constexpr int kCut         = -2;   // silence

enum class Kind : uint8_t { Kick = 0, Snare, Hat, Ghost };
enum class Style : int { Amen = 0, Jungle, TwoStep, Roller, Liquid, Neuro, HalfTime, Breakcore, Original, Count };   // add to the end only: projects save the number

struct Slice
{
    int start = 0, end = 0;
    int playEnd = 0;           // where the audio stops belonging to this hit's place in the pattern
    int hitEnd = 0;            // where the next drum inside this slice starts, or playEnd if there is none
    int inner = 0, inners = 0; // those further drums, in Loop::innerHits
    int slot = 0;              // position on the slice grid
    float decay = 0;           // how fast the tail dies away, per source sample
    Kind kind = Kind::Ghost;
    float energy = 0, low = 0, mid = 0, high = 0;
};

struct Step
{
    int16_t slice = kTie;
    uint8_t repeats = 1;       // 1, 2, 3, 4, 6, 8 retriggers inside the step
    bool reverse = false;
    bool locked = false;       // survives regeneration
    float gate = 1.0f;
    float pitch = 0.0f;        // semitones
    float pitchRamp = 0.0f;    // semitones added per repeat
    float gain = 1.0f;
    float shift = 0.0f;        // timing feel: how early or late it plays, in steps
};

struct Pattern
{
    int numSteps = 64;
    std::array<Step, kMaxSteps> steps {};
};

struct Loop
{
    std::vector<float> L, R;
    double rate = 44100.0;
    bool builtIn = false;      // the break that ships in the plugin, not one the player loaded
    int bars = 1;
    int begin = 0;             // the bars start here ...
    double used = 0;           // ... and last this many samples (0 = the whole file)
    int slots = 16;            // slice grid positions in the loop
    int numSlices = 0;
    std::array<Slice, kMaxSlices> slices {};
    std::vector<int> innerHits;               // drums that fall between two steps, see Slice::inner
    std::array<float, kMaxSteps> groove {};   // timing of each 16th against the grid, in steps

    int length() const { return (int) L.size(); }
    double bpm() const { return length() > 0 ? bars * 240.0 * rate / span() : 0.0; }
    double span() const { return used > 0 ? used : (double) length(); }
    double samplesPer16th() const { return span() / (bars * 16.0); }

    // Where every beat is (bars * 4 + 1 of them), when the drummer was followed. Empty: dead even.
    std::vector<double> beats;
    double timeOf (double step) const          // 16ths from the start of the loop -> sample
    {
        if (beats.size() < 2) return begin + step * samplesPer16th();
        const int b = std::clamp ((int) std::floor (step / 4.0), 0, (int) beats.size() - 2);
        return beats[(size_t) b] + (beats[(size_t) b + 1] - beats[(size_t) b]) * (step / 4.0 - b);
    }
    double stepAt (double sample) const        // and back
    {
        if (beats.size() < 2) return (sample - begin) / samplesPer16th();
        int b = 0;
        while (b + 2 < (int) beats.size() && sample >= beats[(size_t) b + 1]) ++b;
        return 4.0 * (b + (sample - beats[(size_t) b]) / (beats[(size_t) b + 1] - beats[(size_t) b]));
    }
};

struct GenParams
{
    Style style = Style::Jungle;
    float chaos = 0.35f, rolls = 0.5f, reverse = 0.25f;
    int phraseBars = 4;
    int seed = 1;
    bool evolve = true;

    bool operator== (const GenParams& o) const
    {
        return style == o.style && chaos == o.chaos && rolls == o.rolls && reverse == o.reverse
            && phraseBars == o.phraseBars && seed == o.seed && evolve == o.evolve;
    }
};

struct PlayParams
{
    float pitch = 0.0f, gate = 1.0f, gain = 1.0f;
};

//==============================================================================
struct Rng
{
    uint64_t s;
    explicit Rng (uint64_t seed) : s (seed * 0x9E3779B97F4A7C15ull + 0xD1B54A32D192ED03ull) { next(); }

    uint32_t next()
    {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return (uint32_t) ((z ^ (z >> 31)) >> 32);
    }
    float uni()            { return (float) (next() >> 8) * (1.0f / 16777216.0f); }
    bool chance (float p)  { return uni() < p; }
    int range (int n)      { return n <= 0 ? 0 : (int) (next() % (uint32_t) n); }
};

//==============================================================================
// Analysis: runs off the audio thread.

constexpr float kQuietest = 0.10f, kMask = 0.8f;   // hit detection, against the biggest hit

struct Hit { int at = 0; float strength = 0; float low = 0, mid = 0; };   // low and mid: level against the loudest

// Three bands, each from its own two-pole filter so a kick's fundamental does not leak
// into the mid band: below 150 Hz, 250 Hz to 4 kHz, above 4 kHz.
struct Bands
{
    std::vector<float> lo, md, hi;

    explicit Bands (const Loop& lp)
    {
        const size_t len = lp.L.size();
        lo.resize (len);  md.resize (len);  hi.resize (len);
        const auto coeff = [&] (float hz) { return 1.0f - std::exp (-6.2831853f * hz / (float) lp.rate); };
        const float aLo = coeff (150.0f), aMid = coeff (250.0f), aHi = coeff (4000.0f);
        float l1 = 0, l2 = 0, m1 = 0, m2 = 0, m3 = 0, m4 = 0, h1 = 0, h2 = 0;
        for (size_t i = 0; i < len; ++i)
        {
            const float x = 0.5f * (lp.L[i] + lp.R[i]);
            l1 += aLo * (x - l1);  l2 += aLo * (l1 - l2);
            m1 += aMid * (x - m1);            const float hpA = x - m1;
            m2 += aMid * (hpA - m2);          const float hpB = hpA - m2;
            m3 += aHi * (hpB - m3);  m4 += aHi * (m3 - m4);
            h1 += aHi * (x - h1);             const float hA = x - h1;
            h2 += aHi * (hA - h2);
            lo[i] = l2;  md[i] = m4;  hi[i] = hA - h2;
        }
    }
};

// Every hit in the file. Works on the rise in level (in decibels) of each band, so a quiet hat
// or ghost snare counts even when it lands on the tail of something louder.
inline std::vector<Hit> findHits (const Loop& lp, const Bands& bands)
{
    std::vector<Hit> hits;
    const int len = lp.length();
    const int hop = std::max (8, (int) (lp.rate / 700.0));
    const int frames = len / hop;
    if (frames < 8) return hits;

    // The band that jumps most counts in full and the others a little, so a hat that only shows
    // up in the top band is not outscored by the wobble in a kick.
    std::vector<float> flux ((size_t) frames, 0.0f), strongest ((size_t) frames, 0.0f);
    const std::vector<float>* src[] = { &bands.lo, &bands.md, &bands.hi };
    const float weight[] = { 0.8f, 1.0f, 1.0f };
    const int back[] = { 6, 3, 3 };       // the low band rises slowly
    for (int b = 0; b < 3; ++b)
    {
        std::vector<float> e ((size_t) frames);
        float top = 1.0e-12f;
        for (int f = 0; f < frames; ++f)
        {
            double acc = 0;
            for (int i = f * hop; i < (f + 1) * hop; ++i) acc += (double) (*src[b])[(size_t) i] * (*src[b])[(size_t) i];
            e[(size_t) f] = (float) (acc / hop);
        }
        // Two-frame smoothing for the upper bands, more for the lows, whose cycles are longer than a frame.
        const int smooth = b == 0 ? 6 : 2;
        std::vector<float> sm ((size_t) frames);
        double run = 0;
        for (int f = 0; f < frames; ++f)
        {
            run += e[(size_t) f];
            if (f >= smooth) run -= e[(size_t) (f - smooth)];
            sm[(size_t) f] = (float) (std::max (0.0, run) / smooth);
            top = std::max (top, sm[(size_t) f]);
        }
        const float floorE = top * 3.0e-4f;    // 35 dB under the loudest hit in this band
        for (int f = 0; f < frames; ++f)
        {
            const float now = sm[(size_t) f], was = f >= back[b] ? sm[(size_t) (f - back[b])] : 0.0f;
            const float rise = std::log ((now + floorE) / (was + floorE));
            // Loud hits count for more, but only gently.
            if (rise <= 0) continue;
            const float v = weight[b] * rise * std::pow (std::min (1.0f, now / top), 0.25f);
            flux[(size_t) f] += 0.25f * v;
            strongest[(size_t) f] = std::max (strongest[(size_t) f], v);
        }
    }

    float maxFlux = 1.0e-9f;
    for (int f = 0; f < frames; ++f)
    {
        flux[(size_t) f] += 0.75f * strongest[(size_t) f];
        maxFlux = std::max (maxFlux, flux[(size_t) f]);
    }

    const int apart = std::max (2, (int) (0.028 * lp.rate / hop));
    const int around = std::max (4, (int) (0.12 * lp.rate / hop));
    for (int f = 0; f < frames; ++f)
    {
        const float v = flux[(size_t) f];
        if (v < kQuietest * maxFlux) continue;
        bool peak = true;
        for (int k = std::max (0, f - apart); k <= std::min (frames - 1, f + apart) && peak; ++k)
            peak = k < f ? flux[(size_t) k] < v : flux[(size_t) k] <= v;
        if (! peak) continue;
        double mean = 0;
        int cnt = 0;
        for (int k = std::max (0, f - around); k <= std::min (frames - 1, f + around); ++k) { mean += flux[(size_t) k]; ++cnt; }
        if (v < 2.2 * mean / cnt) continue;

        // Just after a loud hit, only another solid one counts: the rest is that hit's own body.
        if (! hits.empty())
        {
            const double since = (f * hop - hits.back().at) / lp.rate;
            if (v < kMask * maxFlux * hits.back().strength * std::exp (-std::max (0.0, since - 0.03) / 0.04)) continue;
        }

        // Walk back to where the sound starts to rise, sample by sample.
        const int to = std::min (len, (f + 1) * hop), from = std::max (0, to - (int) (0.016 * lp.rate));
        const auto level = [&] (int i) { return std::abs (bands.lo[(size_t) i]) * 0.5f + std::abs (bands.md[(size_t) i]) + std::abs (bands.hi[(size_t) i]); };
        const int quiet = std::max (1, (to - from) / 4);
        float base = 0, high = 0;
        for (int i = from; i < from + quiet; ++i) base = std::max (base, level (i));
        for (int i = from; i < to; ++i)           high = std::max (high, level (i));
        int at = std::max (0, (f - 2) * hop);
        if (high > base * 1.3f)
            for (int i = from; i < to; ++i)
                if (level (i) > base + 0.15f * (high - base)) { at = i; break; }
        // A little run-up, so the player's fade-in does not blunt the attack.
        at = std::max (0, at - (int) (0.0018 * lp.rate));
        if (hits.empty() || at > hits.back().at) hits.push_back ({ at, v / maxFlux });
    }
    float topLow = 1.0e-9f, topMid = 1.0e-9f;
    for (auto& h : hits)
    {
        double a = 0, b = 0;
        const int to = std::min (len, h.at + (int) (0.05 * lp.rate));
        for (int i = h.at; i < to; ++i)
        {
            a += (double) bands.lo[(size_t) i] * bands.lo[(size_t) i];
            b += (double) bands.md[(size_t) i] * bands.md[(size_t) i];
        }
        h.low = (float) std::sqrt (a);  h.mid = (float) std::sqrt (b);
        topLow = std::max (topLow, h.low);  topMid = std::max (topMid, h.mid);
    }
    for (auto& h : hits) { h.low /= topLow;  h.mid /= topMid; }
    return hits;
}

// Follows a drummer from beat to beat, starting at `from` with a guess at the beat length. Each beat is
// looked for near where the last ones say it should be, and the tempo drifts with what is found.
inline std::vector<double> followBeats (const std::vector<Hit>& hits, double from, double beat, double len)
{
    std::vector<double> out { from };
    double t = from, p = beat;
    while (out.size() <= (size_t) kMaxBars * 4)
    {
        const double want = t + p;
        if (want > len + 0.25 * p) break;
        double best = 0.1, off = 0;
        for (const auto& h : hits)
        {
            const double d = h.at - want;
            if (std::abs (d) > 0.12 * p) continue;
            const double w = (0.3 + h.strength) * std::exp (-d * d / (2.0 * 0.0016 * p * p));
            if (w > best) { best = w; off = d; }
        }
        t = want + 0.8 * off;
        p = std::clamp (p + 0.25 * off, beat * 0.94, beat * 1.06);
        out.push_back (t);
    }
    return out;
}

// How much a set of beats sounds like a bar of drums: every hit near a 16th (straight or swung), snares on
// 2 and 4, kicks on 1.
struct Feel { double fit = 0, back = 0; };
inline Feel feelOf (const std::vector<Hit>& hits, const Loop& grid)
{
    constexpr double loose = 13.0;
    const double steps = grid.bars * 16.0, per16ms = grid.samplesPer16th() / grid.rate * 1000.0;
    const double luck = std::min (0.95, loose * 2.5066 / per16ms * std::erf (per16ms / (2.0 * 1.41421 * loose)));
    Feel f;
    f.fit = -1.0;
    for (const double swing : { 0.0, 0.12, 0.22, 0.33 })
    {
        double sum = 0, total = 1.0e-9;
        for (const auto& h : hits)
        {
            const double x = grid.stepAt (h.at);
            if (x < -0.2 || x > steps) continue;
            const double even = std::abs (x - 2.0 * std::round (x / 2.0));
            const double odd = std::abs (x - 1.0 - swing - 2.0 * std::round ((x - 1.0 - swing) / 2.0));
            const double ms = std::min (even, odd) * per16ms;
            sum += h.strength * std::exp (-(ms * ms) / (2.0 * loose * loose));
            total += h.strength;
        }
        f.fit = std::max (f.fit, (sum / total - luck) / (1.0 - luck) - (swing > 0 ? 0.04 : 0.0));
    }
    double mid[4] {}, low[4] {};
    for (int b = 0; b < grid.bars * 4; ++b)
    {
        double m = 0, l = 0;
        for (const auto& h : hits)
            if (std::abs (grid.stepAt (h.at) - b * 4) * per16ms < 40.0) { m = std::max (m, (double) h.mid); l = std::max (l, (double) h.low); }
        mid[b & 3] += m / grid.bars;  low[b & 3] += l / grid.bars;
    }
    f.back = 0.5 * (mid[1] + mid[3]) - 0.5 * (mid[0] + mid[2]) + 0.6 * (low[0] - 0.5 * (low[1] + low[3]));
    return f;
}

// How well the hits sit on a 16th grid: 1 is spot on, 0 is what random hits would score. Without
// that correction the finest grid always wins, because everything is close to some line of it.
inline double gridFit (const std::vector<Hit>& hits, double begin, double per16, double end, double rate)
{
    constexpr double loose = 13.0;    // ms, a human drummer's looseness
    double sum = 0, total = 1.0e-9;
    for (const auto& h : hits)
    {
        if (h.at < begin - 0.02 * rate || h.at > end) continue;
        const double x = (h.at - begin) / per16;
        const double ms = (x - std::round (x)) * per16 / rate * 1000.0;
        sum += h.strength * std::exp (-(ms * ms) / (2.0 * loose * loose));
        total += h.strength;
    }
    const double per16ms = per16 / rate * 1000.0;
    const double luck = std::min (0.95, loose * 2.5066 / per16ms * std::erf (per16ms / (2.0 * 1.41421 * loose)));
    return (sum / total - luck) / (1.0 - luck);
}

// Where the bars are. Most loops are trimmed to a whole number of bars, but some have silence
// in front, a tail behind or a few extra beats, and those are measured from the hits instead.
// hostBpm and namedBpm (from the file) settle "2 bars at 87 or 4 at 174?"; 0 = not known.
inline void findBars (Loop& lp, const std::vector<Hit>& hits, int barsRequested, double hostBpm, double namedBpm, bool follow)
{
    const double len = lp.length(), rate = lp.rate;
    const auto bpmOf = [&] (double used, int b) { return b * 240.0 * rate / used; };
    // A break labelled 90 is just as much a 180 one. In a 174 project it has to be read that way,
    // or every hit is squeezed into half its length.
    const auto fromName = [&] (double bpm)
    {
        const double d = std::log2 (bpm / namedBpm);
        return hostBpm > 20.0 ? std::min (std::abs (d), std::min (std::abs (d - 1.0), std::abs (d + 1.0))) : std::abs (d);
    };
    const auto taste = [&] (double bpm)
    {
        double d = 0.5 * std::abs (std::log2 (bpm / 118.0));
        if (bpm > 190.0) d += 3.0 * std::log2 (bpm / 190.0);
        if (bpm < 68.0)  d += 3.0 * std::log2 (68.0 / bpm);
        if (hostBpm > 20.0)  d += std::abs (std::log2 (bpm / hostBpm));
        if (namedBpm > 20.0) d += 4.0 * fromName (bpm);
        return d;
    };

    double bestTrim = -1.0e9, trimFit = 0;
    lp.begin = 0;
    lp.used = len;
    lp.bars = barsRequested > 0 ? std::min (barsRequested, kMaxBars) : 1;
    for (int b : { 1, 2, 4, 8 })
    {
        if (barsRequested > 0) b = lp.bars;
        const double fit = gridFit (hits, 0, len / (b * 16), len, rate);
        const double score = fit - 0.4 * taste (bpmOf (len, b));
        if (score > bestTrim) { bestTrim = score; trimFit = fit; lp.bars = b; }
        if (barsRequested > 0) break;
    }
    const double trimBpm = bpmOf (len, lp.bars);
    const bool nameAgrees = namedBpm <= 20.0 || fromName (trimBpm) < 0.017;
    if (hits.size() < 6 || (nameAgrees && (namedBpm > 20.0 || trimFit > 0.55))) return;

    if (follow)
    {
        // Played by a person, or not cut to whole bars. Follow the beat from each likely first hit at every
        // tempo, and keep the reading that is most like a bar of drums.
        const auto worth = [&] (const Loop& g, int skipped, double cover)   // cover: how much of the file is used, and more if it ends on a bar
        {
            const auto f = feelOf (hits, g);
            return f.fit + 0.35 * f.back + 0.15 * cover - 0.25 * taste (bpmOf (g.used, g.bars)) - 0.1 * skipped;
        };
        Loop trimmed, trial;
        trimmed.rate = trial.rate = rate;
        trimmed.bars = lp.bars;  trimmed.used = len;
        double best = worth (trimmed, 0, 2.0) + 0.05;
        std::vector<double> found;
        int foundBars = 0, skipped = 0;
        for (const auto& h : hits)
        {
            if (skipped > 2 || h.at > 0.25 * len) break;
            if (h.strength < 0.3f) continue;
            for (double bpm = 62.0; bpm <= 200.0; bpm *= 1.012)
            {
                auto beats = followBeats (hits, h.at, 60.0 / bpm * rate, len);
                const int have = ((int) beats.size() - 1) / 4;
                int b = 0;
                if (barsRequested > 0) b = have >= lp.bars ? lp.bars : 0;
                else for (int c : { 1, 2, 4, 8 }) if (have >= c) b = c;
                if (b == 0) continue;
                const bool wholeBars = (beats.size() - 1) % 4 == 0 && std::abs (beats.back() - len) < 0.2 * 60.0 / bpm * rate;
                const double cover = b * 4.0 / (double) (beats.size() - 1) + (wholeBars ? 1.0 : 0.0);
                beats.resize ((size_t) b * 4 + 1);
                trial.bars = b;  trial.begin = h.at;  trial.used = beats.back() - h.at;
                trial.beats = std::move (beats);
                const double score = worth (trial, skipped, cover);
                if (score > best) { best = score; found = trial.beats; foundBars = b; }
            }
            ++skipped;
        }
        if (foundBars > 0)
        {
            lp.bars = foundBars;
            lp.beats = std::move (found);
            lp.begin = (int) lp.beats.front();
            lp.used = lp.beats.back() - lp.beats.front();
        }
        return;
    }

    // Projects from before 0.3: try every tempo from the first solid hit.
    int first = hits.front().at;
    for (const auto& h : hits) if (h.strength > 0.3f) { first = h.at; break; }
    double best = -1.0e9, bestFit = 0, bestPer16 = 0;
    int bestBars = 0;
    for (double bpm = 60.0; bpm <= 200.0; bpm += 0.1)
    {
        const double per16 = 15.0 / bpm * rate;
        const double have = (len - first) / (per16 * 16.0) + 0.06;    // a clipped last tail is fine
        int b = 0;
        if (barsRequested > 0) b = have >= lp.bars ? lp.bars : 0;
        else for (int c : { 1, 2, 4, 8 }) if (have >= c) b = c;
        if (b == 0) continue;
        const double fit = gridFit (hits, first, per16, first + b * 16 * per16, rate);
        const double cover = std::min (1.0, b / have);
        const double score = fit + 0.15 * cover - 0.25 * taste (bpm);
        if (score > best) { best = score; bestFit = fit; bestPer16 = per16; bestBars = b; }
    }
    if (bestBars == 0 || bestFit < 0.5 || bestFit < trimFit + 0.2) return;

    // Nearly the whole file after all, or a triplet feel posing as another tempo: it was trimmed.
    const double share = bestPer16 * 16.0 * bestBars / len;
    if (std::abs (share - 1.0) < 0.012 || std::abs (share - 2.0 / 3.0) < 0.008 || std::abs (share - 4.0 / 3.0) < 0.016) return;

    // Straight-line fit through the hits for the exact tempo.
    double sw = 0, sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (const auto& h : hits)
    {
        const double x = std::round ((h.at - first) / bestPer16);
        if (x < 0 || x > bestBars * 16) continue;
        if (std::abs ((h.at - first) - x * bestPer16) > 0.2 * bestPer16) continue;
        const double w = h.strength, y = h.at - first;
        sw += w; sx += w * x; sy += w * y; sxx += w * x * x; sxy += w * x * y;
    }
    const double det = sw * sxx - sx * sx;
    if (det > 1.0e-9)
    {
        const double slope = (sw * sxy - sx * sy) / det;
        if (std::abs (slope / bestPer16 - 1.0) < 0.01) bestPer16 = slope;
    }
    lp.begin = first;
    lp.bars = bestBars;
    lp.used = bestPer16 * 16.0 * bestBars;
}

// A 95 bpm break in a 174 project would have every hit cut to half its length. Counted as 190 it plays
// at nearly its own speed, so that is how it is read. A long one then fills the eight bars with its first half.
inline void fitToProject (Loop& lp, double hostBpm)
{
    if (hostBpm / lp.bpm() < 1.6) return;
    const int old = lp.bars, beats = std::min (old * 2, kMaxBars) * 4;
    std::vector<double> fine;
    for (int i = 0; i <= beats; ++i) fine.push_back (lp.timeOf (i * 2.0));
    lp.bars = beats / 4;
    lp.beats = std::move (fine);
    lp.begin = (int) lp.beats.front();
    lp.used = lp.beats.back() - lp.beats.front();
}

inline void classify (Loop& lp)
{
    const int n = lp.numSlices;
    if (n <= 0) return;

    float maxE = 1.0e-12f, maxLow = 1.0e-12f, maxMid = 1.0e-12f;
    for (int i = 0; i < n; ++i)
    {
        maxE   = std::max (maxE, lp.slices[(size_t) i].energy);
        maxLow = std::max (maxLow, lp.slices[(size_t) i].low);
        maxMid = std::max (maxMid, lp.slices[(size_t) i].mid);
    }

    int kicks = 0, snares = 0;
    for (int i = 0; i < n; ++i)
    {
        auto& s = lp.slices[(size_t) i];
        const float t = std::sqrt (s.energy / maxE);
        const float lowFrac = s.low / std::max (1.0e-12f, s.energy);

        if (s.low / maxLow > 0.35f && lowFrac > 0.35f) { s.kind = Kind::Kick; ++kicks; }
        else if (t < 0.2f)                             s.kind = Kind::Ghost;
        else if (s.mid / maxMid > 0.35f)               { s.kind = Kind::Snare; ++snares; }
        else                                           s.kind = Kind::Hat;
    }

    // Every break needs at least one kick and one snare to anchor on.
    if (kicks == 0)
    {
        int best = 0;
        for (int i = 1; i < n; ++i)
            if (lp.slices[(size_t) i].low > lp.slices[(size_t) best].low) best = i;
        lp.slices[(size_t) best].kind = Kind::Kick;
    }
    if (snares == 0 && n > 1)
    {
        int best = -1;
        for (int i = 0; i < n; ++i)
        {
            const auto& s = lp.slices[(size_t) i];
            if (s.kind == Kind::Kick) continue;
            if (best < 0 || s.mid + s.high > lp.slices[(size_t) best].mid + lp.slices[(size_t) best].high) best = i;
        }
        if (best >= 0) lp.slices[(size_t) best].kind = Kind::Snare;
    }
}

// barsRequested 0 = work it out. gridPerBar is 8, 16 or 32. With `atHits` there is one slice per
// hit; without it the loop is cut into equal pieces.
inline void analyse (Loop& lp, int barsRequested, int gridPerBar, bool atHits, double hostBpm = 0, double namedBpm = 0,
                     const std::vector<double>* savedBeats = nullptr, bool follow = true)
{
    const int len = lp.length();
    lp.numSlices = 0;
    lp.begin = 0;
    lp.used = 0;
    lp.groove.fill (0.0f);
    lp.innerHits.clear();
    lp.beats.clear();
    if (len < 256) return;
    if (lp.R.size() != lp.L.size()) lp.R = lp.L;

    const Bands bands (lp);
    const auto hits = findHits (lp, bands);
    if (savedBeats != nullptr && savedBeats->size() >= 5 && savedBeats->size() <= (size_t) kMaxBars * 4 + 1)
    {
        // A project remembers its beats, so it reopens the same whatever the tempo is by then.
        lp.beats = *savedBeats;
        lp.bars = (int) (lp.beats.size() - 1) / 4;
        lp.begin = (int) lp.beats.front();
        lp.used = lp.beats.back() - lp.beats.front();
    }
    else
    {
        findBars (lp, hits, barsRequested, hostBpm, namedBpm, follow);
        if (follow && barsRequested == 0 && hostBpm > 20.0) fitToProject (lp, hostBpm);
    }

    lp.slots = std::clamp (lp.bars * gridPerBar, 1, kMaxSlices);
    const double slotSteps = lp.bars * 16.0 / lp.slots;
    const int loopEnd = std::min (len, (int) std::lround (lp.timeOf (lp.bars * 16.0)));

    // One hit per grid position, the strongest if two land on the same one. A hit that loses
    // out stays inside the slice before it, so nothing goes missing.
    std::vector<Hit> bySlot ((size_t) lp.slots, Hit { -1, 0.0f });
    bySlot[0] = { lp.begin, 1.0f };
    if (atHits)
    {
        for (const auto& h : hits)
        {
            const int slot = (int) std::lround (lp.stepAt (h.at) / slotSteps);
            if (slot < 1 || slot >= lp.slots || h.at >= loopEnd - 64) continue;
            auto& have = bySlot[(size_t) slot];
            if (have.at < 0 || h.strength > have.strength) have = h;
        }
        int found = 0;
        for (const auto& h : bySlot) found += h.at >= 0;
        if (found < lp.bars * 2) atHits = false;       // a pad, or too washed out: nothing to go on
    }
    if (! atHits)
        for (int i = 1; i < lp.slots; ++i)
            bySlot[(size_t) i] = { std::min (loopEnd - 1, (int) std::lround (lp.timeOf (i * slotSteps))), 0.0f };

    int n = 0;
    for (int i = 0; i < lp.slots; ++i)
    {
        const int at = bySlot[(size_t) i].at;
        if (at < 0 || (n > 0 && at < lp.slices[(size_t) (n - 1)].start + 32)) continue;
        auto& s = lp.slices[(size_t) n++];
        s = Slice();
        s.start = at;
        s.slot = i;
    }
    lp.numSlices = n;

    const auto onStep = [&] (int slot) { return (long) slot * lp.bars * 16 % lp.slots == 0; };
    const int window = (int) (0.07 * lp.rate);
    for (int i = 0; i < n; ++i)
    {
        auto& s = lp.slices[(size_t) i];
        s.end = i + 1 < n ? lp.slices[(size_t) (i + 1)].start : loopEnd;
        // The pattern moves in 16ths. A hit between two of them plays as part of the one before.
        int j = i + 1;
        if (onStep (s.slot)) while (j < n && ! onStep (lp.slices[(size_t) j].slot)) ++j;
        s.playEnd = j < n ? lp.slices[(size_t) j].start : loopEnd;

        // Other drums in here. Two within 45 ms are one flam, and stay together.
        s.inner = (int) lp.innerHits.size();
        for (const auto& h : hits)
            if (h.at > (s.inners > 0 ? lp.innerHits.back() : s.start) + (int) (0.045 * lp.rate) && h.at < s.playEnd - (int) (0.01 * lp.rate))
            {
                lp.innerHits.push_back (h.at);
                ++s.inners;
            }
        s.hitEnd = s.inners > 0 ? lp.innerHits[(size_t) s.inner] : s.playEnd;

        const int w = std::max (1, std::min (window, s.end - s.start));
        double a = 0, b = 0, c = 0;
        for (int k = s.start; k < std::min (len, s.start + w); ++k)
        {
            a += bands.lo[(size_t) k] * bands.lo[(size_t) k];
            b += bands.md[(size_t) k] * bands.md[(size_t) k];
            c += bands.hi[(size_t) k] * bands.hi[(size_t) k];
        }
        s.low = (float) (a / w);  s.mid = (float) (b / w);  s.high = (float) (c / w);
        s.energy = s.low + s.mid + s.high;

        // How fast the second half dies away, for holding the hit longer than it was recorded.
        const int q = (s.hitEnd - s.start) / 4;
        double e3 = 1.0e-12, e4 = 1.0e-12;
        for (int k = 0; k < q; ++k)
        {
            const double x = lp.L[(size_t) (s.start + 2 * q + k)], y = lp.L[(size_t) (s.start + 3 * q + k)];
            e3 += x * x;  e4 += y * y;
        }
        const double slowest = 0.693 / (0.07 * lp.rate);
        s.decay = (float) std::clamp (q > 0 ? 0.5 * std::log (e3 / e4) / q : slowest, slowest, slowest * 8.0);
    }

    // The timing feel. A step with no hit of its own borrows the usual timing of steps like it.
    if (atHits)
    {
        const int steps = std::min (kMaxSteps, lp.bars * 16);
        std::vector<float> usual[2];
        std::array<bool, kMaxSteps> known {};
        for (int i = 0; i < n; ++i)
        {
            const auto& s = lp.slices[(size_t) i];
            if (! onStep (s.slot)) continue;
            const int step = (int) ((long) s.slot * lp.bars * 16 / lp.slots);
            if (step <= 0 || step >= steps) continue;
            const float g = (float) std::clamp (lp.stepAt (s.start) - step, -0.5, 0.5);
            lp.groove[(size_t) step] = g;
            known[(size_t) step] = true;
            usual[step & 1].push_back (g);
        }
        for (auto& u : usual) std::sort (u.begin(), u.end());
        for (int i = 1; i < steps; ++i)
            if (! known[(size_t) i] && ! usual[i & 1].empty())
                lp.groove[(size_t) i] = usual[i & 1][usual[i & 1].size() / 2];
    }

    classify (lp);
}

//==============================================================================
// Generator

struct StyleDef
{
    const char* name;
    bool templated;            // true: kicks and snares are placed on a fixed template
    uint16_t kicks, snares;    // 16th-step bit masks
    float chaos, rolls, rev;   // scaling of the three macro knobs
    float ghost;               // how readily ghost snares get added
    float pitchFx;             // how much pitch play the style uses
};

inline const StyleDef& styleDef (Style s)
{
    constexpr uint16_t b0 = 1, b4 = 1 << 4, b6 = 1 << 6, b8 = 1 << 8, b10 = 1 << 10, b12 = 1 << 12;
    static const StyleDef defs[] = {
        { "Amen",      false, 0, 0,                                        1.0f,  1.0f,  1.0f, 0.0f,  0.3f },
        { "Jungle",    false, 0, 0,                                        1.4f,  1.25f, 1.0f, 0.0f,  0.7f },
        { "Two-Step",  true,  (uint16_t) (b0 | b10),      (uint16_t) (b4 | b12), 0.8f,  0.9f,  0.8f, 0.25f, 0.2f },
        { "Roller",    true,  (uint16_t) (b0 | b10),      (uint16_t) (b4 | b12), 0.7f,  0.7f,  0.6f, 0.85f, 0.1f },
        { "Liquid",    true,  (uint16_t) (b0 | b10),      (uint16_t) (b4 | b12), 0.45f, 0.5f,  1.0f, 0.4f,  0.0f },
        { "Neuro",     true,  (uint16_t) (b0 | b6 | b10), (uint16_t) (b4 | b12), 1.0f,  1.1f,  0.7f, 0.3f,  1.0f },
        { "Half-Time", true,  (uint16_t) (b0 | b10),      b8,                    0.6f,  0.8f,  1.2f, 0.3f,  0.4f },
        { "Breakcore", false, 0, 0,                                        2.2f,  1.6f,  1.3f, 0.0f,  1.0f },
        { "Original",  false, 0, 0,                                        1.0f,  0.5f,  0.5f, 0.0f,  0.0f },
    };
    return defs[std::clamp ((int) s, 0, (int) Style::Count - 1)];
}

struct Pools
{
    std::array<int16_t, kMaxSlices> idx[4];
    int count[4] { 0, 0, 0, 0 };

    explicit Pools (const Loop& lp)
    {
        for (int i = 0; i < lp.numSlices; ++i)
        {
            const int k = (int) lp.slices[(size_t) i].kind;
            int pos = count[k]++;
            // strongest first
            while (pos > 0 && lp.slices[(size_t) idx[k][(size_t) (pos - 1)]].energy < lp.slices[(size_t) i].energy)
            {
                idx[k][(size_t) pos] = idx[k][(size_t) (pos - 1)];
                --pos;
            }
            idx[k][(size_t) pos] = (int16_t) i;
        }
    }

    int resolve (Kind k) const
    {
        static const int order[4][4] = { { 0, 1, 2, 3 }, { 1, 2, 0, 3 }, { 2, 3, 1, 0 }, { 3, 2, 1, 0 } };
        for (int j = 0; j < 4; ++j)
            if (count[order[(int) k][j]] > 0) return order[(int) k][j];
        return 0;
    }

    // One of the strongest `top` slices of that kind.
    int pick (Kind k, Rng& r, int top) const
    {
        const int kk = resolve (k);
        return idx[kk][(size_t) r.range (std::min (top, count[kk]))];
    }

    // One of the weakest half.
    int pickWeak (Kind k, Rng& r) const
    {
        const int kk = resolve (k);
        const int c = count[kk];
        return idx[kk][(size_t) (c - 1 - r.range (std::max (1, c / 2)))];
    }
};

// The slice that starts on this step of the original loop, or a tie if the previous hit is still ringing.
inline int homeSlice (const Loop& lp, int bar, int step)
{
    const int q = (bar % lp.bars) * 16 + step;
    const int denom = lp.bars * 16;
    const long num = (long) q * lp.slots;
    if (num % denom != 0) return kTie;
    const int slot = (int) (num / denom);
    for (int i = 0; i < lp.numSlices && lp.slices[(size_t) i].slot <= slot; ++i)
        if (lp.slices[(size_t) i].slot == slot) return i;
    return kTie;
}

// A slice of the same kind and nearly the same loudness, so a swap is heard as another take of the same drum.
inline int similarSlice (const Loop& lp, int slice, Rng& r)
{
    int found = -1, seen = 0;
    const auto& a = lp.slices[(size_t) slice];
    for (int i = 0; i < lp.numSlices; ++i)
    {
        const auto& b = lp.slices[(size_t) i];
        if (i == slice || b.kind != a.kind || b.energy > a.energy * 2.5f || b.energy * 2.5f < a.energy) continue;
        if (r.range (++seen) == 0) found = i;
    }
    return found;
}

// The Original style: the loop as it was played, with one or two small changes in a bar. The first
// bar of a longer phrase is left alone. Each change is one a drummer could have made.
inline void varyLightly (std::array<Step, 16>& row, const std::array<std::array<Step, 16>, kMaxBars>& base, const Loop& lp,
                         int srcBar, int srcBars, int mainSnare, float chaos, float inten, Rng& r)
{
    const float want = chaos * (inten > 0.9f ? 6.0f : inten > 0.5f ? 4.5f : 3.0f);
    const int changes = (int) want + (r.chance (want - std::floor (want)) ? 1 : 0);
    const auto light = [&] (int s)
    {
        const int sl = row[(size_t) s].slice;
        return sl >= 0 && (lp.slices[(size_t) sl].kind == Kind::Hat || lp.slices[(size_t) sl].kind == Kind::Ghost);
    };
    const auto anyStep = [&] (auto wanted)
    {
        int found = -1, seen = 0;
        for (int s = 1; s < 16; ++s) if (wanted (s) && r.range (++seen) == 0) found = s;
        return found;
    };

    for (int c = 0; c < changes; ++c)
    {
        const float x = r.uni();
        if (x < 0.26f && srcBars > 1)
        {
            // The same beat from another bar of the loop.
            const int beat = 1 + r.range (3), other = (srcBar + 1 + r.range (srcBars - 1)) % srcBars;
            if (base[(size_t) other][(size_t) (beat * 4)].slice >= 0)
                for (int k = beat * 4; k < beat * 4 + 4; ++k) row[(size_t) k] = base[(size_t) other][(size_t) k];
        }
        else if (x < 0.52f)
        {
            // Another take of the same drum.
            const int s = anyStep ([&] (int i) { return row[(size_t) i].slice >= 0; });
            if (s > 0) if (const int other = similarSlice (lp, row[(size_t) s].slice, r); other >= 0) row[(size_t) s].slice = (int16_t) other;
        }
        else if (x < 0.68f)
        {
            // A hat or ghost note played twice.
            const int s = anyStep (light);
            if (s > 0) { row[(size_t) s].repeats = 2; row[(size_t) s].gain = 0.85f; }
        }
        else if (x < 0.80f)
        {
            // A hat or ghost note left out: the hit before it rings on.
            const int s = anyStep (light);
            if (s > 0) row[(size_t) s] = Step();
        }
        else
        {
            // A soft snare in one of the usual places, if nothing loud is there.
            static const int spots[] = { 7, 9, 15 };
            const int s = spots[r.range (3)];
            if (row[(size_t) s].slice < 0 || light (s))
            {
                row[(size_t) s].slice = (int16_t) mainSnare;
                row[(size_t) s].gain = 0.35f;
                row[(size_t) s].repeats = 1;
            }
        }
    }
}

// How heavily a bar gets edited: quiet at the top of the phrase, biggest in the last bar.
inline float barIntensity (int bar, int bars)
{
    if (bar == bars - 1) return 1.0f;
    if (bars >= 4 && bar == bars / 2 - 1) return 0.6f;
    if (bar % 2 == 1) return 0.35f;
    return 0.12f;
}

// Writes a new pattern into `pat`, keeping any locked steps it already holds.
// `variation` changes the edits and fills but not the underlying groove.
inline void generate (Pattern& pat, const Loop& lp, const GenParams& gp, uint32_t variation)
{
    const int bars = std::clamp (gp.phraseBars, 1, kMaxBars);
    Pattern out;
    out.numSteps = bars * kStepsPerBar;

    if (lp.numSlices > 0)
    {
        const Pools pools (lp);
        const StyleDef& def = styleDef (gp.style);
        const float chaos = std::clamp (gp.chaos, 0.0f, 1.0f);
        const float rolls = std::clamp (gp.rolls, 0.0f, 1.0f);
        const float revAmt = std::clamp (gp.reverse, 0.0f, 1.0f);
        const auto kindOf = [&] (int sl) { return sl >= 0 ? lp.slices[(size_t) sl].kind : Kind::Ghost; };

        // The groove: fixed for a given seed and style.
        Rng groove ((uint64_t) gp.seed * (uint64_t) 2654435761u + (uint64_t) 101 + (uint64_t) gp.style * (uint64_t) 977);
        const int mainKick  = pools.pick (Kind::Kick, groove, 1);
        const int mainSnare = pools.pick (Kind::Snare, groove, 1);
        const int altKick   = pools.pick (Kind::Kick, groove, 3);

        const int srcBars = std::min (lp.bars, kMaxBars);
        std::array<std::array<Step, 16>, kMaxBars> base {};
        for (int b = 0; b < srcBars; ++b)
        {
            for (int s = 0; s < 16; ++s)
            {
                Step st;
                const int h = homeSlice (lp, b, s);
                st.slice = (int16_t) h;
                st.shift = b + s == 0 ? 0.0f : lp.groove[(size_t) (b * 16 + s)];

                if (def.templated)
                {
                    const uint16_t bit = (uint16_t) (1u << s);
                    if (def.kicks & bit)        st.slice = (int16_t) mainKick;
                    else if (def.snares & bit)  st.slice = (int16_t) mainSnare;
                    else
                    {
                        const Kind k = kindOf (h);
                        if (h < 0 || k == Kind::Kick || k == Kind::Snare)
                        {
                            // A strong hit that is off the template, or a gap: swap in something light.
                            const bool fill = gp.style == Style::Roller || (h >= 0 && groove.chance (0.6f));
                            st.slice = fill ? (int16_t) pools.pick (groove.chance (0.7f) ? Kind::Hat : Kind::Ghost, groove, 4)
                                            : (int16_t) kTie;
                            st.gain = 0.8f;
                        }
                        if ((s == 7 || s == 9 || s == 14) && groove.chance (def.ghost))
                        {
                            st.slice = (int16_t) pools.pickWeak (pools.count[(int) Kind::Ghost] > 0 ? Kind::Ghost : Kind::Snare, groove);
                            st.gain = 0.5f;
                        }
                        if ((s == 3 || s == 11) && groove.chance (0.1f + 0.2f * chaos))
                        {
                            st.slice = (int16_t) altKick;
                            st.gain = 0.85f;
                        }
                    }
                }
                base[(size_t) b][(size_t) s] = st;
            }
        }

        for (int bar = 0; bar < bars; ++bar)
        {
            auto row = base[(size_t) (bar % srcBars)];
            const float inten = barIntensity (bar, bars);
            Rng r ((uint64_t) gp.seed * (uint64_t) 1000003 + (uint64_t) variation * (uint64_t) 8191 + (uint64_t) bar * (uint64_t) 131
                   + (uint64_t) gp.style * (uint64_t) 31 + (uint64_t) 17);

            const bool anchorFree = gp.style == Style::Breakcore;
            const auto isProtected = [&] (int s)
            {
                if (def.templated) return (((def.kicks | def.snares) >> s) & 1) != 0;
                if (anchorFree)    return s == 0 && bar == 0;
                if (s == 0)        return true;
                if (s == 4 || s == 12) return kindOf (row[(size_t) s].slice) == Kind::Snare;
                return false;
            };

            // Decide the end-of-bar roll first, so the edits leave room for it.
            int rollLen = 0;
            const float pRoll = std::clamp (rolls * def.rolls * (0.04f + 0.96f * std::pow (inten, 1.5f)), 0.0f, 1.0f);
            if (r.chance (pRoll))
            {
                if (gp.style == Style::Original) rollLen = 2;
                else if (inten > 0.9f)  rollLen = r.chance (rolls * 0.5f) ? 8 : 4;
                else if (inten > 0.5f)  rollLen = r.chance (0.5f) ? 4 : 2;
                else                    rollLen = 2;
            }
            const int rollStart = 16 - rollLen;

            const bool original = gp.style == Style::Original;
            if (original && (bar > 0 || bars == 1))
                varyLightly (row, base, lp, bar % srcBars, srcBars, mainSnare, chaos, inten, r);

            // Edits.
            int lastTrig = row[0].slice >= 0 ? row[0].slice : mainKick;
            for (int s = (anchorFree && bar > 0) ? 0 : 1; s < rollStart; ++s)
            {
                Step& st = row[(size_t) s];
                if (original) { if (st.slice >= 0) lastTrig = st.slice; continue; }
                const bool prot = isProtected (s);
                const float posW = s < 8 ? 0.4f : (s < 12 ? 0.8f : 1.3f);
                const float p = std::clamp (chaos * def.chaos * inten * posW * (prot ? 0.15f : 1.0f), 0.0f, 0.95f);

                if (r.chance (p))
                {
                    const float wSwap = 30, wStut = 20, wDouble = 18, wCut = prot ? 0.0f : 10.0f,
                                wPitch = 14 * def.pitchFx, wGate = 8;
                    float x = r.uni() * (wSwap + wStut + wDouble + wCut + wPitch + wGate);

                    if ((x -= wSwap) < 0)
                    {
                        if (prot)                               st.slice = (int16_t) pools.pick (kindOf (st.slice), r, 3);
                        else if (anchorFree || chaos > 0.6f)    st.slice = (int16_t) r.range (lp.numSlices);
                        else                                    st.slice = (int16_t) pools.pick (r.chance (0.6f) ? Kind::Hat : Kind::Ghost, r, 6);
                    }
                    else if ((x -= wStut) < 0)
                    {
                        st.slice = (int16_t) lastTrig;
                        st.gain = 0.9f;
                    }
                    else if ((x -= wDouble) < 0)
                    {
                        if (st.slice < 0) st.slice = (int16_t) lastTrig;
                        st.repeats = (uint8_t) (chaos > 0.7f && r.chance (0.3f) ? 4 : (r.chance (0.15f) ? 3 : 2));
                    }
                    else if ((x -= wCut) < 0)
                    {
                        st.slice = (int16_t) kCut;
                    }
                    else if ((x -= wPitch) < 0)
                    {
                        static const float semis[] = { -12.0f, -7.0f, -5.0f, 7.0f, 12.0f };
                        if (st.slice < 0) st.slice = (int16_t) lastTrig;
                        st.pitch = semis[r.range (5)];
                    }
                    else
                    {
                        st.gate = 0.4f;
                    }
                }
                if (st.slice >= 0) lastTrig = st.slice;
            }

            // The roll: retriggers that speed up into the next bar.
            if (rollLen > 0)
            {
                static const uint8_t reps2[] = { 2, 4 };
                static const uint8_t reps4[] = { 1, 1, 2, 4 };
                static const uint8_t reps8[] = { 1, 1, 1, 1, 2, 2, 4, 4 };
                const uint8_t* reps = rollLen == 2 ? reps2 : (rollLen == 4 ? reps4 : reps8);

                const float pick = r.uni();
                const int src = pick < 0.65f ? mainSnare : (pick < 0.8f ? mainKick : lastTrig);

                float ramp = 0.0f;
                if (def.pitchFx > 0.0f && r.chance (0.25f + 0.5f * def.pitchFx))
                {
                    static const float amounts[] = { 5.0f, 7.0f, 12.0f };
                    const float dir = gp.style == Style::Neuro ? -1.0f : (r.chance (0.5f) ? 1.0f : -1.0f);
                    ramp = dir * amounts[r.range (3)];
                }

                for (int k = 0; k < rollLen; ++k)
                {
                    const float prog = rollLen > 1 ? (float) k / (float) (rollLen - 1) : 1.0f;
                    Step st;
                    st.slice = (int16_t) src;
                    st.repeats = reps[k];
                    st.gain = 0.55f + 0.45f * prog;
                    st.pitch = ramp * prog;
                    st.pitchRamp = ramp / (float) rollLen / (float) reps[k];
                    row[(size_t) (rollStart + k)] = st;
                }
            }

            // A reversed hit that swells into an anchor.
            const float pRev = std::clamp (revAmt * def.rev * (0.2f + 0.8f * inten), 0.0f, 1.0f);
            if (r.chance (pRev))
            {
                const float w = r.uni();
                int pos = w < 0.5f ? 15 : (w < 0.7f ? 11 : (w < 0.85f ? 7 : 3));
                if (pos >= rollStart) pos = rollStart - 1;
                if (pos >= 1 && ! isProtected (pos))
                {
                    const int src = r.chance (0.6f) ? mainSnare : pools.pick (r.chance (0.5f) ? Kind::Kick : Kind::Snare, r, 3);
                    Step st;
                    st.slice = (int16_t) src;
                    st.reverse = true;
                    st.shift = row[(size_t) pos].shift;
                    if (pos >= 2 && ! isProtected (pos - 1) && r.chance (0.5f))
                    {
                        // Two steps long, at half speed, so it covers the same audio.
                        st.pitch = -12.0f;
                        st.shift = row[(size_t) (pos - 1)].shift;
                        row[(size_t) (pos - 1)] = st;
                        row[(size_t) pos] = Step();
                    }
                    else
                    {
                        row[(size_t) pos] = st;
                    }
                }
            }

            for (int s = 0; s < 16; ++s)
                out.steps[(size_t) (bar * 16 + s)] = row[(size_t) s];
        }
    }

    for (int i = 0; i < kMaxSteps; ++i)
        if (pat.steps[(size_t) i].locked)
            out.steps[(size_t) i] = pat.steps[(size_t) i];
    out.steps[0].shift = 0.0f;   // the phrase always starts on the beat

    pat = out;
}

//==============================================================================
// Playback

// Finds which step is sounding at `p` (in steps from the start of the phrase) once each step's
// timing is taken into account, and which retrigger inside it.
inline void locate (const Pattern& pat, double p, int& idx, int& sub)
{
    const auto shiftOf = [&] (int i) { return i > 0 && i < pat.numSteps ? (double) pat.steps[(size_t) i].shift : 0.0; };
    int i = std::clamp ((int) std::floor (p), 0, pat.numSteps - 1);
    if (i + 1 < pat.numSteps && p >= i + 1 + shiftOf (i + 1)) ++i;
    else if (i > 0 && p < i + shiftOf (i))                    --i;
    const Step& st = pat.steps[(size_t) i];
    const int reps = st.slice >= 0 ? std::max (1, (int) st.repeats) : 1;
    const double at = i + shiftOf (i), len = i + 1 + shiftOf (i + 1) - at;
    idx = i;
    sub = reps > 1 ? std::clamp ((int) ((p - at) / len * reps), 0, reps - 1) : 0;
}

class Player
{
public:
    void prepare (double hostRate)
    {
        rate = hostRate;
        // Equal fade in and out, overlapped, so consecutive slices rejoin without a dip.
        fade = std::max (8, (int) (rate * 0.0015));
        attack = fade;
        reset();
    }

    void reset()       { run.slice = -1; for (auto& v : voices) v.active = false; }
    void releaseAll()  { run.slice = -1; for (auto& v : voices) if (v.active) { if (v.wait > 0) v.active = false; v.remaining = std::min (v.remaining, fade); } }

    // Returns the slice that was triggered, or -1.
    int trigger (const Loop& lp, const Pattern& pat, int idx, int sub, double stepSamples, const PlayParams& pp)
    {
        const Step& st = pat.steps[(size_t) idx];
        if (st.slice == kTie) return -1;
        releaseAll();
        if (st.slice < 0 || st.slice >= lp.numSlices) return -1;

        const Slice& sl = lp.slices[(size_t) st.slice];
        const int reps = std::max (1, (int) st.repeats);

        int span = 1;
        if (reps == 1)
            while (span < pat.numSteps && pat.steps[(size_t) ((idx + span) % pat.numSteps)].slice == kTie)
                ++span;

        const double semis = (double) pp.pitch + st.pitch + st.pitchRamp * sub;
        const double inc = lp.rate / rate * std::pow (2.0, semis / 12.0);

        const int next = idx + span;
        const double nextShift = next < pat.numSteps ? pat.steps[(size_t) next].shift : 0.0;
        double hostLen = stepSamples * std::max (0.05, span + nextShift - (idx > 0 ? st.shift : 0.0f)) / reps;
        const float gate = std::clamp (st.gate * pp.gate, 0.05f, 1.0f);
        const int len = lp.length();
        const double avail = std::max (4.0, (double) (std::min (sl.hitEnd, len) - sl.start));
        if (st.reverse)
        {
            // Too little audio to fill the gap: start later, so the swell still ends on the next hit.
            const double wait = std::max (0.0, hostLen - avail / inc);
            hostLen = (hostLen - wait) * gate;
            if (hostLen < 4.0) return st.slice;
            Voice& v = start (lp, sl, sl.start, avail, hostLen, -inc, st.gain);
            v.pos = std::min ((double) len - 2.0, sl.start + hostLen * inc - 1.0);
            v.wait = (int) wait;
            return st.slice;
        }
        hostLen *= gate;
        if (hostLen < 4.0) return st.slice;

        // Further drums in the slice belong to this part of the bar. In their own place they are played
        // too, moved to the project's tempo; anywhere else they would land on top of the next hit.
        const long at = (long) sl.slot * lp.bars * 16;
        const bool ownPlace = reps == 1 && sl.inners > 0 && at % lp.slots == 0 && at / lp.slots % 16 == idx % 16;
        const double onset = lp.stepAt (sl.start);
        double first = hostLen;
        if (ownPlace && (lp.stepAt (sl.hitEnd) - onset) * stepSamples < hostLen - 2 * fade)
        {
            first = (lp.stepAt (sl.hitEnd) - onset) * stepSamples;
            run = Run();
            run.slice = st.slice;  run.next = first;  run.end = hostLen;  run.onset = onset;  run.step = stepSamples;
            run.inc = inc;  run.gain = st.gain;  run.overlap = gate >= 1.0f;
        }
        start (lp, sl, sl.start, avail, first + (first < hostLen || gate >= 1.0f ? fade : 0), inc, st.gain);
        return st.slice;
    }

    void render (const Loop& lp, float& outL, float& outR)
    {
        const int len = lp.length();
        const float* L = lp.L.data();
        const float* R = lp.R.data();
        if (run.slice >= 0) nextInner (lp);
        for (auto& v : voices)
        {
            if (! v.active) continue;
            if (v.wait > 0) { --v.wait; continue; }
            const float env = std::min (1.0f, (float) v.age / (float) attack) * std::min (1.0f, (float) v.remaining / (float) fade);
            const int i = (int) std::floor (v.pos);
            const float f = (float) (v.pos - i);
            float g = v.gain * env;
            if (v.inTail) g *= (float) std::exp (-v.decay * std::max (0.0, v.travelled - (v.pos - v.lo)));
            outL += g * hermite (L, len, i, f);
            outR += g * hermite (R, len, i, f);
            v.pos += v.inc;
            if (v.inTail) v.travelled += std::abs (v.inc);
            if (v.inc > 0 && v.pos >= v.hi)
            {
                if (! v.inTail) { v.inTail = true; v.travelled = v.pos - v.lo; }
                v.pos = 2.0 * v.hi - v.pos;
                v.inc = -v.inc;
            }
            else if (v.inTail && v.inc < 0 && v.pos <= v.lo)
            {
                v.pos = 2.0 * v.lo - v.pos;
                v.inc = -v.inc;
            }
            ++v.age;
            if (--v.remaining <= 0) v.active = false;
        }
    }

private:
    struct Voice { bool active = false; double pos = 0, inc = 1; int remaining = 0, age = 0, wait = 0; float gain = 1;
                   bool inTail = false; double lo = 0, hi = 0, decay = 0, travelled = 0; };

    // The drums inside a slice, still to be played after its first one. Times are host samples from the trigger.
    struct Run { int slice = -1, k = 0; double age = 0, next = 0, end = 0, onset = 0, step = 1, inc = 1; float gain = 1; bool overlap = true; };
    Run run;

    Voice& start (const Loop& lp, const Slice& sl, int from, double avail, double hostLen, double inc, float gain)
    {
        Voice* v = &voices[0];
        for (auto& c : voices)
        {
            if (! c.active) { v = &c; break; }
            if (c.remaining < v->remaining) v = &c;
        }
        *v = Voice();
        v->active = true;
        v->remaining = (int) hostLen;       // a fade longer than its place, overlapping the next hit's fade-in
        v->gain = gain;
        v->inc = inc;
        v->pos = from;
        // If the hit has to last longer than the audio there is, its tail bounces back and forth and fades.
        v->hi = from + avail + fade * std::abs (inc);
        v->lo = std::max (from + avail * 0.5, from + avail - 0.05 * lp.rate);
        v->decay = sl.decay;
        return *v;
    }

    void nextInner (const Loop& lp)
    {
        if (run.age++ < run.next) return;
        const Slice& sl = lp.slices[(size_t) run.slice];
        const int from = lp.innerHits[(size_t) (sl.inner + run.k)];
        const bool last = ++run.k >= sl.inners;
        const int to = last ? std::min (sl.playEnd, lp.length()) : lp.innerHits[(size_t) (sl.inner + run.k)];
        const double begin = run.next, until = last ? run.end : std::min (run.end, std::max (begin + 4.0, (lp.stepAt (to) - run.onset) * run.step));
        for (auto& v : voices) if (v.active) v.remaining = std::min (v.remaining, fade);
        start (lp, sl, from, std::max (4.0, (double) (to - from)), until - begin + (until < run.end || run.overlap ? fade : 0), run.inc, run.gain);
        run.next = until;
        if (last || until >= run.end - 2 * fade) run.slice = -1;
    }

    static float at (const float* d, int len, int i) { return i >= 0 && i < len ? d[i] : 0.0f; }
    static float hermite (const float* d, int len, int i, float f)
    {
        const float y0 = at (d, len, i - 1), y1 = at (d, len, i), y2 = at (d, len, i + 1), y3 = at (d, len, i + 2);
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * f + c2) * f + c1) * f + y1;
    }

    std::array<Voice, 4> voices;
    double rate = 44100.0;
    int fade = 128, attack = 16;
};

inline int64_t floorDiv (int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }

// Renders `pat` once through at the given tempo. Used for dragging audio out.
inline void renderPattern (const Loop& lp, const Pattern& pat, const PlayParams& pp, double hostRate, double bpm,
                           std::vector<float>& L, std::vector<float>& R)
{
    Player player;
    player.prepare (hostRate);
    const double stepSamples = hostRate * 60.0 / std::max (20.0, bpm) / 4.0;
    const int total = (int) std::lround (stepSamples * pat.numSteps);
    L.assign ((size_t) total, 0.0f);
    R.assign ((size_t) total, 0.0f);
    if (lp.numSlices <= 0) return;

    int64_t lastKey = -1;
    for (int i = 0; i < total; ++i)
    {
        int idx = 0, sub = 0;
        locate (pat, i / stepSamples, idx, sub);
        const int64_t key = (int64_t) idx * 64 + sub;
        if (key != lastKey) { lastKey = key; player.trigger (lp, pat, idx, sub, stepSamples, pp); }
        float l = 0, r = 0;
        player.render (lp, l, r);
        L[(size_t) i] = l * pp.gain;
        R[(size_t) i] = r * pp.gain;
    }
}

//==============================================================================
class Engine
{
public:
    void prepare (double hostRate) { rate = hostRate; player.prepare (hostRate); lastKey = kNoKey; curStep = kNoKey; }

    // Audio thread only from here down, apart from snapshot() and the ui getters.
    void setLoop (Loop* l) { loop = l; player.reset(); dirty = true; lastKey = kNoKey; curStep = kNoKey; }
    Loop* getLoop() const  { return loop; }

    void setStep (int idx, const Step& s)
    {
        if (idx < 0 || idx >= kMaxSteps) return;
        beginWrite();
        pattern.steps[(size_t) idx] = s;
        pattern.steps[(size_t) idx].locked = true;
        endWrite();
    }
    void unlockStep (int idx)
    {
        if (idx < 0 || idx >= kMaxSteps) return;
        pattern.steps[(size_t) idx].locked = false;
        dirty = true;
    }
    void unlockAll()
    {
        for (auto& s : pattern.steps) s.locked = false;
        dirty = true;
    }
    void setKind (int slice, Kind k)
    {
        if (loop == nullptr || slice < 0 || slice >= loop->numSlices) return;
        loop->slices[(size_t) slice].kind = k;
        dirty = true;
    }

    void process (float* L, float* R, int n, double ppq, double bpm, bool playing, const GenParams& gp, const PlayParams& pp)
    {
        std::fill (L, L + n, 0.0f);
        std::fill (R, R + n, 0.0f);

        if (loop == nullptr || loop->numSlices <= 0)
        {
            uiStep.store (-1, std::memory_order_relaxed);
            uiSlice.store (-1, std::memory_order_relaxed);
            return;
        }

        const int phraseSteps = std::clamp (gp.phraseBars, 1, kMaxBars) * kStepsPerBar;
        const double stepSamples = rate * 60.0 / std::max (20.0, bpm) / 4.0;
        const double posSteps = ppq * 4.0;
        const double incSteps = 1.0 / stepSamples;

        const auto variationAt = [&] (int64_t gi) { return gp.evolve ? (uint32_t) floorDiv (gi, phraseSteps) : 0u; };

        if (dirty || ! (gp == lastGp))
            regenerate (gp, playing ? variationAt ((int64_t) std::floor (posSteps)) : lastVariation);

        if (! playing)
        {
            if (lastKey != kNoKey) player.releaseAll();
            lastKey = kNoKey;
            curStep = kNoKey;
            uiStep.store (-1, std::memory_order_relaxed);
            uiSlice.store (-1, std::memory_order_relaxed);
            for (int i = 0; i < n; ++i)
            {
                player.render (*loop, L[i], R[i]);
                L[i] *= pp.gain;  R[i] *= pp.gain;
            }
            return;
        }

        int idx = 0;
        for (int i = 0; i < n; ++i)
        {
            const double p = posSteps + i * incSteps;
            const int64_t gi = (int64_t) std::floor (p);
            if (gi != curStep)
            {
                curStep = gi;
                const uint32_t v = variationAt (gi);
                if (v != lastVariation) regenerate (gp, v);
                uiStep.store ((int) (gi - floorDiv (gi, phraseSteps) * phraseSteps), std::memory_order_relaxed);
            }
            const int64_t phraseStart = floorDiv (gi, phraseSteps) * phraseSteps;
            int sub = 0;
            locate (pattern, p - (double) phraseStart, idx, sub);
            const int64_t key = (phraseStart + idx) * 64 + sub;
            if (key != lastKey)
            {
                lastKey = key;
                const int s = player.trigger (*loop, pattern, idx, sub, stepSamples, pp);
                if (s >= 0) uiSlice.store (s, std::memory_order_relaxed);
            }

            player.render (*loop, L[i], R[i]);
            L[i] *= pp.gain;  R[i] *= pp.gain;
        }
    }

    // Any thread. Copies the current pattern; false if the audio thread kept writing.
    bool snapshot (Pattern& dst) const
    {
        for (int attempt = 0; attempt < 8; ++attempt)
        {
            const uint32_t v1 = version.load (std::memory_order_acquire);
            if (v1 & 1u) continue;
            dst = pattern;
            if (version.load (std::memory_order_acquire) == v1) return true;
        }
        return false;
    }

    int playingStep() const   { return uiStep.load (std::memory_order_relaxed); }
    int playingSlice() const  { return uiSlice.load (std::memory_order_relaxed); }
    uint32_t patternVersion() const { return version.load (std::memory_order_relaxed); }
    const Pattern& currentPattern() const { return pattern; }

private:
    static constexpr int64_t kNoKey = INT64_MIN;

    void beginWrite() { version.fetch_add (1, std::memory_order_release); }
    void endWrite()   { version.fetch_add (1, std::memory_order_release); }

    void regenerate (const GenParams& gp, uint32_t variation)
    {
        beginWrite();
        generate (pattern, *loop, gp, variation);
        endWrite();
        lastGp = gp;
        lastVariation = variation;
        dirty = false;
    }

    Loop* loop = nullptr;
    Pattern pattern;
    Player player;
    GenParams lastGp;
    uint32_t lastVariation = 0;
    bool dirty = true;
    double rate = 44100.0;
    int64_t lastKey = kNoKey, curStep = kNoKey;
    std::atomic<uint32_t> version { 0 };
    std::atomic<int> uiStep { -1 }, uiSlice { -1 };
};

} // namespace amen
