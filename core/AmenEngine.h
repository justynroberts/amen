// Amen! core engine. No JUCE in here, so it can be tested headless.
//
//   Loop      a loaded break, sliced and classified (kick / snare / hat / ghost)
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
enum class Style : int { Amen = 0, Jungle, TwoStep, Roller, Liquid, Neuro, HalfTime, Breakcore, Count };

struct Slice
{
    int start = 0, end = 0;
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
    int bars = 1;
    int numSlices = 0;
    std::array<Slice, kMaxSlices> slices {};

    int length() const { return (int) L.size(); }
    double bpm() const { return length() > 0 ? bars * 240.0 * rate / length() : 0.0; }
    double samplesPer16th() const { return length() / (bars * 16.0); }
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

inline int guessBars (double seconds)
{
    int best = 1;
    double bestDist = 1.0e9;
    for (int b : { 1, 2, 4, 8 })
    {
        const double bpm = b * 240.0 / std::max (0.01, seconds);
        const double d = std::abs (std::log2 (bpm / 140.0));
        if (d < bestDist) { bestDist = d; best = b; }
    }
    return best;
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

// barsRequested 0 = guess. gridPerBar is 8, 16 or 32.
inline void analyse (Loop& lp, int barsRequested, int gridPerBar, bool snap)
{
    const int len = lp.length();
    lp.numSlices = 0;
    if (len < 256) return;
    if (lp.R.size() != lp.L.size()) lp.R = lp.L;

    lp.bars = barsRequested > 0 ? std::min (barsRequested, kMaxBars) : guessBars (len / lp.rate);
    const int n = std::clamp (lp.bars * gridPerBar, 1, kMaxSlices);

    // Three bands, each from its own two-pole filter so a kick's fundamental does not leak
    // into the mid band: below 150 Hz, 250 Hz to 4 kHz, above 4 kHz.
    std::vector<float> lo ((size_t) len), md ((size_t) len), hi ((size_t) len);
    const auto coeff = [&] (float hz) { return 1.0f - std::exp (-6.2831853f * hz / (float) lp.rate); };
    const float aLo = coeff (150.0f), aMid = coeff (250.0f), aHi = coeff (4000.0f);
    float l1 = 0, l2 = 0, m1 = 0, m2 = 0, m3 = 0, m4 = 0, h1 = 0, h2 = 0;
    for (int i = 0; i < len; ++i)
    {
        const float x = 0.5f * (lp.L[(size_t) i] + lp.R[(size_t) i]);
        l1 += aLo * (x - l1);  l2 += aLo * (l1 - l2);
        m1 += aMid * (x - m1);            const float hpA = x - m1;
        m2 += aMid * (hpA - m2);          const float hpB = hpA - m2;
        m3 += aHi * (hpB - m3);  m4 += aHi * (m3 - m4);
        h1 += aHi * (x - h1);             const float hA = x - h1;
        h2 += aHi * (hA - h2);
        lo[(size_t) i] = l2;  md[(size_t) i] = m4;  hi[(size_t) i] = hA - h2;
    }

    // Onset strength per frame.
    const int hop = std::max (16, (int) (lp.rate / 700.0));
    const int frames = len / hop;
    std::vector<float> env ((size_t) std::max (1, frames)), onset ((size_t) std::max (1, frames));
    float maxOnset = 1.0e-9f;
    for (int f = 0; f < frames; ++f)
    {
        double acc = 0;
        for (int i = f * hop; i < (f + 1) * hop; ++i)
            acc += lo[(size_t) i] * lo[(size_t) i] + md[(size_t) i] * md[(size_t) i] + 2.0f * hi[(size_t) i] * hi[(size_t) i];
        env[(size_t) f] = (float) std::sqrt (acc / hop);
        onset[(size_t) f] = f >= 2 ? std::max (0.0f, env[(size_t) f] - env[(size_t) (f - 2)]) : env[(size_t) f];
        maxOnset = std::max (maxOnset, onset[(size_t) f]);
    }

    // Slice starts: equal grid, optionally pulled onto the nearest transient.
    const double gridLen = (double) len / n;
    const int minLen = std::max (32, (int) (gridLen * 0.25));
    int prev = 0;
    lp.slices[0].start = 0;
    for (int i = 1; i < n; ++i)
    {
        int start = (int) std::lround (i * gridLen);
        if (snap && frames > 4)
        {
            const int gf = start / hop;
            const int w = std::max (1, (int) (gridLen * 0.3 / hop));
            int bestF = -1;
            float bestScore = 0.12f * maxOnset;
            for (int f = std::max (2, gf - w); f <= std::min (frames - 1, gf + w); ++f)
            {
                const float score = onset[(size_t) f] * (1.0f - 0.5f * (float) std::abs (f - gf) / (float) w);
                if (score > bestScore) { bestScore = score; bestF = f; }
            }
            if (bestF >= 0) start = (bestF - 2) * hop;
        }
        start = std::clamp (start, prev + minLen, len - minLen * (n - i));
        lp.slices[(size_t) i].start = start;
        prev = start;
    }

    const int window = (int) (0.07 * lp.rate);
    for (int i = 0; i < n; ++i)
    {
        auto& s = lp.slices[(size_t) i];
        s.end = i + 1 < n ? lp.slices[(size_t) (i + 1)].start : len;
        const int w = std::max (1, std::min (window, s.end - s.start));
        double a = 0, b = 0, c = 0;
        for (int k = s.start; k < s.start + w; ++k)
        {
            a += lo[(size_t) k] * lo[(size_t) k];
            b += md[(size_t) k] * md[(size_t) k];
            c += hi[(size_t) k] * hi[(size_t) k];
        }
        s.low = (float) (a / w);  s.mid = (float) (b / w);  s.high = (float) (c / w);
        s.energy = s.low + s.mid + s.high;
    }

    lp.numSlices = n;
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

inline int homeSlice (const Loop& lp, int bar, int step)
{
    const int q = (bar % lp.bars) * 16 + step;
    const int denom = lp.bars * 16;
    const long num = (long) q * lp.numSlices;
    return num % denom == 0 ? (int) (num / denom) : kTie;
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
                if (inten > 0.9f)       rollLen = r.chance (rolls * 0.5f) ? 8 : 4;
                else if (inten > 0.5f)  rollLen = r.chance (0.5f) ? 4 : 2;
                else                    rollLen = 2;
            }
            const int rollStart = 16 - rollLen;

            // Edits.
            int lastTrig = row[0].slice >= 0 ? row[0].slice : mainKick;
            for (int s = (anchorFree && bar > 0) ? 0 : 1; s < rollStart; ++s)
            {
                Step& st = row[(size_t) s];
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
                    if (pos >= 2 && ! isProtected (pos - 1) && r.chance (0.5f))
                    {
                        // Two steps long, at half speed, so it covers the same audio.
                        st.pitch = -12.0f;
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

    pat = out;
}

//==============================================================================
// Playback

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

    void reset()       { for (auto& v : voices) v.active = false; }
    void releaseAll()  { for (auto& v : voices) if (v.active) v.remaining = std::min (v.remaining, fade); }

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

        double hostLen = stepSamples * span / reps;
        const double srcAvail = st.reverse ? (double) (sl.end - sl.start)
                                           : std::min (lp.samplesPer16th() * span / reps, (double) (lp.length() - sl.start));
        hostLen = std::min (hostLen, srcAvail / inc);
        const float gate = std::clamp (st.gate * pp.gate, 0.05f, 1.0f);
        hostLen *= gate;
        if (hostLen < 4.0) return st.slice;
        if (! st.reverse && gate >= 1.0f) hostLen += fade;   // overlap into the next hit's fade-in

        Voice* v = &voices[0];
        for (auto& c : voices)
        {
            if (! c.active) { v = &c; break; }
            if (c.remaining < v->remaining) v = &c;
        }
        v->active = true;
        v->age = 0;
        v->remaining = (int) hostLen;
        v->gain = st.gain;
        v->inc = st.reverse ? -inc : inc;
        v->pos = st.reverse ? std::min ((double) lp.length() - 2.0, sl.start + hostLen * inc - 1.0) : (double) sl.start;
        return st.slice;
    }

    void render (const Loop& lp, float& outL, float& outR)
    {
        const int len = lp.length();
        const float* L = lp.L.data();
        const float* R = lp.R.data();
        for (auto& v : voices)
        {
            if (! v.active) continue;
            const float env = std::min (1.0f, (float) v.age / (float) attack) * std::min (1.0f, (float) v.remaining / (float) fade);
            const int i = (int) std::floor (v.pos);
            const float f = (float) (v.pos - i);
            const float g = v.gain * env;
            outL += g * hermite (L, len, i, f);
            outR += g * hermite (R, len, i, f);
            v.pos += v.inc;
            ++v.age;
            if (--v.remaining <= 0) v.active = false;
        }
    }

private:
    struct Voice { bool active = false; double pos = 0, inc = 1; int remaining = 0, age = 0; float gain = 1; };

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
        const double p = i / stepSamples;
        const int idx = std::min (pat.numSteps - 1, (int) p);
        const Step& st = pat.steps[(size_t) idx];
        const int reps = st.slice >= 0 ? std::max (1, (int) st.repeats) : 1;
        const int sub = reps > 1 ? std::min (reps - 1, (int) ((p - idx) * reps)) : 0;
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
            idx = (int) (gi - floorDiv (gi, phraseSteps) * phraseSteps);

            const Step& st = pattern.steps[(size_t) idx];
            const int reps = st.slice >= 0 ? std::max (1, (int) st.repeats) : 1;
            const int sub = reps > 1 ? std::min (reps - 1, (int) ((p - (double) gi) * reps)) : 0;
            const int64_t key = gi * 64 + sub;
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
