// Headless tests for the Amen! core.
//   c++ -O2 -std=c++17 -I core tests/core_tests.cpp -o core_tests && ./core_tests [wav-output-dir]
#include "AmenEngine.h"
#include "DemoBreak.h"

#include <cstdio>
#include <cstring>
#include <string>

using namespace amen;

static int failures = 0;
#define CHECK(cond, msg) do { if (! (cond)) { ++failures; std::printf ("FAIL  %s  (line %d)\n", msg, __LINE__); } else std::printf ("ok    %s\n", msg); } while (0)

static void writeWav (const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int rate)
{
    FILE* f = std::fopen (path.c_str(), "wb");
    if (! f) return;
    const uint32_t n = (uint32_t) L.size(), bytes = n * 4;
    const auto u32 = [&] (uint32_t v) { std::fwrite (&v, 4, 1, f); };
    const auto u16 = [&] (uint16_t v) { std::fwrite (&v, 2, 1, f); };
    std::fwrite ("RIFF", 1, 4, f); u32 (36 + bytes); std::fwrite ("WAVEfmt ", 1, 8, f);
    u32 (16); u16 (1); u16 (2); u32 ((uint32_t) rate); u32 ((uint32_t) rate * 4); u16 (4); u16 (16);
    std::fwrite ("data", 1, 4, f); u32 (bytes);
    for (uint32_t i = 0; i < n; ++i)
    {
        u16 ((uint16_t) (int16_t) (std::clamp (L[i], -1.0f, 1.0f) * 32767.0f));
        u16 ((uint16_t) (int16_t) (std::clamp (R[i], -1.0f, 1.0f) * 32767.0f));
    }
    std::fclose (f);
}

static bool samePattern (const Pattern& a, const Pattern& b)
{
    if (a.numSteps != b.numSteps) return false;
    for (int i = 0; i < a.numSteps; ++i)
    {
        const Step& x = a.steps[(size_t) i]; const Step& y = b.steps[(size_t) i];
        if (x.slice != y.slice || x.repeats != y.repeats || x.reverse != y.reverse || x.pitch != y.pitch || x.gate != y.gate) return false;
    }
    return true;
}

static void printPattern (const Loop& lp, const Pattern& p)
{
    for (int b = 0; b < p.numSteps / 16; ++b)
    {
        std::printf ("      bar %d  ", b + 1);
        for (int s = 0; s < 16; ++s)
        {
            const Step& st = p.steps[(size_t) (b * 16 + s)];
            char c = '.';
            if (st.slice == kCut) c = '-';
            else if (st.slice >= 0) c = "KSHg"[(int) lp.slices[(size_t) st.slice].kind];
            std::printf ("%c%c", c, st.reverse ? '<' : (st.repeats > 1 ? (char) ('0' + st.repeats) : ' '));
            if (s % 4 == 3) std::printf (" ");
        }
        std::printf ("\n");
    }
}

int main (int argc, char** argv)
{
    const std::string outDir = argc > 1 ? argv[1] : "";

    Loop lp;
    makeDemoBreak (lp);
    analyse (lp, 0, 16, true);

    std::printf ("loop: %d samples, %d bars, %.1f bpm, %d slices\n      kinds ", lp.length(), lp.bars, lp.bpm(), lp.numSlices);
    for (int i = 0; i < lp.numSlices; ++i) std::printf ("%c%s", "KSHg"[(int) lp.slices[(size_t) i].kind], i % 16 == 15 ? " " : "");
    std::printf ("\n");

    CHECK (lp.bars == 2, "bar count guessed as 2");
    {
        // Every step the built-in break plays something on, and no others.
        const char* want[] = { "x.x.x.xxxxxxx.xx", "x.x.x.xxxxxxx.xx" };
        bool all = true, none = true;
        for (int i = 0; i < 32; ++i)
        {
            const bool hit = homeSlice (lp, i / 16, i % 16) >= 0;
            if (want[i / 16][i % 16] == 'x') all = all && hit; else none = none && ! hit;
        }
        CHECK (all, "every hit in the break gets its own slice");
        CHECK (none, "nothing is sliced where there is no hit");
    }
    CHECK (std::abs (lp.bpm() - 165.0) < 0.1, "source tempo reads 165");
    const auto kind = [&] (int i) { return lp.slices[(size_t) i].kind; };            // by slice
    const auto at = [&] (int step) { return kind (homeSlice (lp, step / 16, step % 16)); };   // by step
    CHECK (at (0) == Kind::Kick && at (2) == Kind::Kick && at (10) == Kind::Kick && at (11) == Kind::Kick && at (16) == Kind::Kick, "kicks classified");
    CHECK (at (4) == Kind::Snare && at (12) == Kind::Snare && at (20) == Kind::Snare && at (28) == Kind::Snare && at (31) == Kind::Snare, "snares classified");
    CHECK (at (6) == Kind::Hat || at (6) == Kind::Ghost, "hat is not mistaken for a kick or snare");
    bool mono = true;
    for (int i = 1; i < lp.numSlices; ++i) mono = mono && lp.slices[(size_t) i].start > lp.slices[(size_t) (i - 1)].start && lp.slices[(size_t) (i - 1)].end == lp.slices[(size_t) i].start;
    CHECK (mono && lp.slices[(size_t) (lp.numSlices - 1)].end == lp.length(), "slices are contiguous and ordered");

    // Swung hits should have pulled the odd slice starts later than the plain grid.
    const double grid = lp.samplesPer16th();
    CHECK (lp.slices[(size_t) homeSlice (lp, 0, 7)].start > (int) (7 * grid) + 50, "transient snap follows the swing");

    // Template styles hold their anchors whatever the chaos.
    {
        GenParams gp; gp.style = Style::TwoStep; gp.chaos = 1.0f; gp.rolls = 0.0f; gp.reverse = 0.0f; gp.phraseBars = 8; gp.seed = 7;
        Pattern p; generate (p, lp, gp, 3);
        bool ok = true;
        for (int b = 0; b < 8; ++b)
        {
            ok = ok && kind (p.steps[(size_t) (b * 16)].slice) == Kind::Kick && kind (p.steps[(size_t) (b * 16 + 10)].slice) == Kind::Kick;
            ok = ok && kind (p.steps[(size_t) (b * 16 + 4)].slice) == Kind::Snare && kind (p.steps[(size_t) (b * 16 + 12)].slice) == Kind::Snare;
        }
        CHECK (ok, "two-step keeps kick on 1 and snares on 2 and 4 at full chaos");
    }

    // Chaos 0, no rolls, no reverse on the Amen style is the original loop.
    {
        GenParams gp; gp.style = Style::Amen; gp.chaos = 0; gp.rolls = 0; gp.reverse = 0; gp.phraseBars = 4;
        Pattern p; generate (p, lp, gp, 0);
        bool ok = true;
        for (int i = 0; i < 64; ++i) ok = ok && p.steps[(size_t) i].slice == homeSlice (lp, i / 16, i % 16) && p.steps[(size_t) i].repeats == 1 && ! p.steps[(size_t) i].reverse;
        CHECK (ok, "Amen style with everything at zero plays the loop straight");
    }

    // Deterministic, seed-sensitive, variation-sensitive.
    {
        GenParams gp; gp.style = Style::Jungle; gp.chaos = 0.6f; gp.rolls = 0.8f; gp.reverse = 0.5f; gp.phraseBars = 4; gp.seed = 42;
        Pattern a, b, c, d;
        generate (a, lp, gp, 0); generate (b, lp, gp, 0);
        CHECK (samePattern (a, b), "same seed gives the same pattern");
        GenParams g2 = gp; g2.seed = 43; generate (c, lp, g2, 0);
        CHECK (! samePattern (a, c), "different seed gives a different pattern");
        generate (d, lp, gp, 1);
        CHECK (! samePattern (a, d), "evolve variation changes the edits");
        bool anchors = true;
        for (int bar = 0; bar < 4; ++bar) anchors = anchors && a.steps[(size_t) (bar * 16)].slice == d.steps[(size_t) (bar * 16)].slice;
        CHECK (anchors, "evolve keeps the downbeats");
        std::printf ("      jungle, seed 42:\n"); printPattern (lp, a);
    }

    // Rolls at full: the last bar ends in retriggers.
    {
        GenParams gp; gp.style = Style::Jungle; gp.chaos = 0.2f; gp.rolls = 1.0f; gp.reverse = 0; gp.phraseBars = 4; gp.seed = 5;
        int rolled = 0;
        for (int v = 0; v < 20; ++v)
        {
            Pattern p; generate (p, lp, gp, (uint32_t) v);
            if (p.steps[63].repeats >= 4) ++rolled;
        }
        CHECK (rolled == 20, "rolls at full always end the phrase on a fast retrigger");
    }

    // Reverse at full shows up, zero never does.
    {
        GenParams gp; gp.style = Style::Liquid; gp.chaos = 0.2f; gp.rolls = 0; gp.phraseBars = 4; gp.seed = 9;
        int with = 0, without = 0;
        for (int v = 0; v < 20; ++v)
        {
            Pattern p, q;
            gp.reverse = 1.0f; generate (p, lp, gp, (uint32_t) v);
            gp.reverse = 0.0f; generate (q, lp, gp, (uint32_t) v);
            for (int i = 0; i < 64; ++i) { with += p.steps[(size_t) i].reverse; without += q.steps[(size_t) i].reverse; }
        }
        CHECK (with >= 20 && without == 0, "reverse knob controls reversed hits");
    }

    // Locked steps survive.
    {
        GenParams gp; gp.phraseBars = 4; gp.chaos = 1.0f;
        Pattern p; generate (p, lp, gp, 0);
        Step mine; mine.slice = 3; mine.reverse = true; mine.repeats = 3; mine.locked = true;
        p.steps[21] = mine;
        generate (p, lp, gp, 9);
        CHECK (p.steps[21].slice == 3 && p.steps[21].reverse && p.steps[21].repeats == 3 && p.steps[21].locked, "locked step survives regeneration");
    }

    // Coarser and finer grids, and odd bar settings, do not break anything.
    {
        bool ok = true;
        for (int grid : { 8, 16, 32 })
            for (int bars : { 0, 1, 2, 4, 8 })
            {
                Loop l2; makeDemoBreak (l2); analyse (l2, bars, grid, true);
                ok = ok && l2.numSlices > 0 && l2.numSlices <= kMaxSlices;
                for (int st = 0; st < (int) Style::Count; ++st)
                {
                    GenParams gp; gp.style = (Style) st; gp.chaos = 1; gp.rolls = 1; gp.reverse = 1; gp.phraseBars = 8;
                    Pattern p; generate (p, l2, gp, 1);
                    for (int i = 0; i < p.numSteps; ++i) ok = ok && p.steps[(size_t) i].slice >= kCut && p.steps[(size_t) i].slice < l2.numSlices;
                }
            }
        CHECK (ok, "every grid, bar count and style generates in-range slices");
    }

    // Render every style through the host-synced engine.
    {
        const double rate = 48000.0, bpm = 174.0;
        bool finite = true, loud = true, bounded = true;
        for (int st = 0; st < (int) Style::Count; ++st)
        {
            Engine e; e.prepare (rate); e.setLoop (&lp);
            GenParams gp; gp.style = (Style) st; gp.chaos = 0.5f; gp.rolls = 0.7f; gp.reverse = 0.4f; gp.phraseBars = 4; gp.seed = 11; gp.evolve = true;
            PlayParams pp;
            const int total = (int) (8 * 240.0 / bpm * rate);
            std::vector<float> L ((size_t) total), R ((size_t) total);
            const int block = 256;
            for (int pos = 0; pos < total; pos += block)
                e.process (L.data() + pos, R.data() + pos, std::min (block, total - pos), pos * bpm / 60.0 / rate, bpm, true, gp, pp);
            double sum = 0; float peak = 0;
            for (int i = 0; i < total; ++i) { finite = finite && std::isfinite (L[(size_t) i]); sum += L[(size_t) i] * L[(size_t) i]; peak = std::max (peak, std::abs (L[(size_t) i])); }
            const double rms = std::sqrt (sum / total);
            std::printf ("      %-10s rms %.3f  peak %.3f\n", styleDef ((Style) st).name, rms, peak);
            loud = loud && rms > 0.02; bounded = bounded && peak < 1.6f;
            if (! outDir.empty()) writeWav (outDir + "/amen-" + styleDef ((Style) st).name + ".wav", L, R, (int) rate);
        }
        CHECK (finite, "output is finite in every style");
        CHECK (loud, "every style makes sound");
        CHECK (bounded, "no runaway peaks");
    }

    // Block size must not change the result.
    {
        const double rate = 44100.0, bpm = 174.0;
        GenParams gp; gp.style = Style::Neuro; gp.chaos = 0.7f; gp.rolls = 0.9f; gp.reverse = 0.5f; gp.seed = 3;
        PlayParams pp; pp.pitch = -2.0f;
        const int total = (int) (4 * 240.0 / bpm * rate);
        std::vector<float> a ((size_t) total), b ((size_t) total), scratch ((size_t) total);
        for (int pass = 0; pass < 2; ++pass)
        {
            Engine e; e.prepare (rate); e.setLoop (&lp);
            const int block = pass == 0 ? 64 : 1024;
            auto& dst = pass == 0 ? a : b;
            for (int pos = 0; pos < total; pos += block)
                e.process (dst.data() + pos, scratch.data() + pos, std::min (block, total - pos), pos * bpm / 60.0 / rate, bpm, true, gp, pp);
        }
        double diff = 0;
        for (int i = 0; i < total; ++i) diff = std::max (diff, (double) std::abs (a[(size_t) i] - b[(size_t) i]));
        std::printf ("      max difference between 64 and 1024 sample blocks: %.6f\n", diff);
        CHECK (diff < 1.0e-3, "block size does not change the audio");
    }

    // Straight playback at the source tempo reproduces the loop (retriggering is transparent).
    {
        GenParams gp; gp.style = Style::Amen; gp.chaos = 0; gp.rolls = 0; gp.reverse = 0; gp.phraseBars = 2; gp.evolve = false;
        Loop flat; makeDemoBreak (flat);
        flat.L.resize (flat.L.size() - flat.L.size() % 32); flat.R.resize (flat.L.size());   // whole samples per step
        analyse (flat, 0, 16, false);                                                        // no snap, exact grid
        Pattern p; generate (p, flat, gp, 0);
        std::vector<float> L, R;
        renderPattern (flat, p, PlayParams(), flat.rate, flat.bpm(), L, R);
        // Skip the opening fade-in, and allow each slice to land one sample late (step
        // boundaries are computed in floating point).
        double err = 0, ref = 0;
        const int n = std::min ((int) L.size(), flat.length());
        for (int i = 200; i < n; ++i)
        {
            const double a = L[(size_t) i] - flat.L[(size_t) i], b = L[(size_t) i] - flat.L[(size_t) (i - 1)];
            err += std::min (a * a, b * b);
            ref += flat.L[(size_t) i] * flat.L[(size_t) i];
        }
        std::printf ("      straight render error: %.1f dB\n", 10.0 * std::log10 (err / ref + 1.0e-12));
        CHECK (err / ref < 0.001, "straight render matches the source loop");
    }

    // The same with slices at the hits: the swing survives.
    {
        GenParams gp; gp.style = Style::Amen; gp.chaos = 0; gp.rolls = 0; gp.reverse = 0; gp.phraseBars = 2; gp.evolve = false;
        Pattern p; generate (p, lp, gp, 0);
        std::vector<float> L, R;
        renderPattern (lp, p, PlayParams(), lp.rate, lp.bpm(), L, R);
        double err = 0, ref = 0;
        for (int i = 200; i < std::min ((int) L.size(), lp.length()) - 1; ++i)
        {
            double best = 1.0e9;
            for (int k = -1; k <= 1; ++k) { const double d = L[(size_t) (i + k)] - lp.L[(size_t) i]; best = std::min (best, d * d); }
            err += best;  ref += lp.L[(size_t) i] * lp.L[(size_t) i];
        }
        std::printf ("      straight render with slices at hits, error: %.1f dB\n", 10.0 * std::log10 (err / ref + 1.0e-12));
        CHECK (err / ref < 0.001, "slicing at hits keeps the loop's own timing");
    }

    // Slower than the source, hits ring on instead of leaving holes.
    {
        Loop ring;                                   // a steady tail under four hits a bar
        ring.rate = 44100.0;
        const int len = (int) (2 * 240.0 / 170.0 * ring.rate);
        Rng noise (5);
        ring.L.resize ((size_t) len);
        for (int i = 0; i < len; ++i)
        {
            const double t = std::fmod ((double) i, len / 8.0) / ring.rate;
            ring.L[(size_t) i] = (float) ((noise.uni() * 2.0 - 1.0) * (0.7 * std::exp (-t / 0.03) + 0.05));
        }
        ring.R = ring.L;
        analyse (ring, 2, 16, true);
        GenParams gp; gp.style = Style::Amen; gp.chaos = 0; gp.rolls = 0; gp.reverse = 0; gp.phraseBars = 2; gp.evolve = false;
        Pattern p; generate (p, ring, gp, 0);
        std::vector<float> L, R;
        renderPattern (ring, p, PlayParams(), 48000.0, 140.0, L, R);
        int quiet = 0;
        for (size_t i = 0; i + 96 < L.size(); i += 96)
        {
            float m = 0;
            for (size_t k = 0; k < 96; ++k) m = std::max (m, std::abs (L[i + k]));
            quiet += m < 0.004f;
        }
        CHECK (ring.numSlices == 8, "eight hits make eight slices");
        CHECK (quiet == 0, "no holes when the project is slower than the loop");
    }

    // Bars are found from the hits when the file is not trimmed, and the project tempo settles octaves.
    {
        Loop messy; makeDemoBreak (messy, 160.0);
        const auto body = messy.L;
        messy.L.insert (messy.L.begin(), 9000, 0.0f);
        messy.L.insert (messy.L.end(), body.begin(), body.begin() + (int) (messy.rate * 0.6));
        messy.R = messy.L;
        analyse (messy, 0, 16, true, 160.0);
        std::printf ("      untrimmed: %d bars, %.2f bpm, starts at %d\n", messy.bars, messy.bpm(), messy.begin);
        CHECK (messy.bars == 2 && std::abs (messy.bpm() - 160.0) < 0.8 && std::abs (messy.begin - 9000) < 300, "silence in front and spare beats behind are left out");

        Loop half; makeDemoBreak (half, 87.0);
        analyse (half, 0, 16, true, 87.0);
        CHECK (half.bars == 2, "an 87 bpm loop in an 87 bpm project is 2 bars");
        makeDemoBreak (half, 87.0);
        analyse (half, 0, 16, true, 0.0, 174.0);
        CHECK (half.bars == 4, "the same loop named 174 is 4 bars");
    }

    // A drummer who drifts, over seven bars, with nothing in the name to go on.
    {
        const auto drums = [] (double bpm, double drift, int bars, bool extra, std::vector<double>& at)
        {
            Loop d;  d.rate = 44100.0;
            Rng noise (9);
            at.clear();
            double t = 0;
            for (int i = 0; i <= bars * 16; ++i) { at.push_back (t); t += 15.0 / (bpm * (1.0 + drift * std::sin (i * 0.11))) * d.rate; }
            d.L.assign ((size_t) at.back(), 0.0f);
            const auto hit = [&] (double from, float level, float tone, double fall)
            {
                for (int i = 0; i < (int) (0.25 * d.rate) && (size_t) (from + i) < d.L.size(); ++i)
                {
                    const double s = i / d.rate;
                    const double body = tone > 0 ? std::sin (6.2831853 * tone * s) : 0.0, hiss = noise.uni() * 2.0 - 1.0;
                    d.L[(size_t) (from + i)] += (float) (level * std::exp (-s / fall) * (tone > 100 ? 0.5 * body + 0.6 * hiss : tone > 0 ? body : hiss));
                }
            };
            for (int i = 0; i < bars * 16; ++i)
            {
                const int s = i % 16;
                if (s == 0 || s == 10) hit (at[(size_t) i], 0.8f, 60.0f, 0.08);
                if (s == 4 || s == 12) hit (at[(size_t) i], 0.7f, 190.0f, 0.05);
                if (s % 2 == 0)        hit (at[(size_t) i], 0.15f, 0.0f, 0.015);
                if (extra && s == 7) { hit (at[(size_t) i], 0.3f, 0.0f, 0.01); hit (at[(size_t) i] + 0.52 * (at[(size_t) i + 1] - at[(size_t) i]), 0.3f, 0.0f, 0.01); hit (at[(size_t) i + 1], 0.4f, 0.0f, 0.015); }
            }
            d.R = d.L;
            return d;
        };
        std::vector<double> at;
        Loop live = drums (112.0, 0.03, 7, false, at);
        analyse (live, 0, 16, true);
        int right = 0;
        for (int b = 0; b < live.bars; ++b)
            for (int s : { 0, 4, 10, 12 })
            {
                const int h = homeSlice (live, b, s);
                right += h >= 0 && std::abs (live.slices[(size_t) h].start - at[(size_t) (b * 16 + s)]) < 0.012 * live.rate
                      && live.slices[(size_t) h].kind == (s == 4 || s == 12 ? Kind::Snare : Kind::Kick);
            }
        std::printf ("      drifting: %d bars, %.1f bpm, %d of %d on their step\n", live.bars, live.bpm(), right, live.bars * 4);
        CHECK (live.bars == 4 && right == 16, "the beat is followed through a drummer's drift and an odd number of bars");

        Loop again = live;
        const auto beats = live.beats;
        analyse (again, 0, 16, true, 90.0, 0.0, &beats);
        CHECK (again.bars == live.bars && again.numSlices == live.numSlices && again.slices[9].start == live.slices[9].start, "saved beats reopen the same at another tempo");

        Loop slow = drums (95.0, 0.0, 4, false, at);
        analyse (slow, 0, 16, true, 174.0);
        CHECK (slow.bars == 8 && std::abs (slow.bpm() - 190.0) < 2.0, "a 95 bpm break in a 174 project counts as 190");
        analyse (slow, 0, 16, true, 174.0, 95.0);
        CHECK (slow.bars == 8, "and so does one named 95");
        analyse (slow, 4, 16, true, 174.0);
        CHECK (slow.bars == 4, "but a number of bars chosen by hand is kept");

        // Two drums inside one 16th.
        Loop pair = drums (120.0, 0.0, 2, true, at);
        analyse (pair, 2, 16, true);
        const int two = homeSlice (pair, 0, 7);
        CHECK (two >= 0 && pair.slices[(size_t) two].inners == 1, "the second drum inside a step is known about");
        if (two >= 0 && pair.slices[(size_t) two].inners == 1)
        {
            const auto loudest = [&] (int step)      // around where the second drum would sound
            {
                Pattern p;  p.numSteps = 32;
                p.steps[(size_t) step].slice = (int16_t) two;
                std::vector<float> L, R;
                renderPattern (pair, p, PlayParams(), pair.rate, 90.0, L, R);
                const double per = pair.rate * 15.0 / 90.0;
                float m = 0;
                for (int i = (int) ((step + 0.50) * per); i < (int) ((step + 0.62) * per); ++i) m = std::max (m, std::abs (L[(size_t) i]));
                return m;
            };
            CHECK (loudest (7) > 0.15f, "in its own place it plays, at the project's tempo");
            CHECK (loudest (10) < 0.03f, "moved elsewhere it is left out");
        }
    }

    // The Original style stays close to the loop.
    {
        int same = 0, all = 0, differing = 0;
        bool firstBar = true, anchored = true;
        for (int seed = 0; seed < 200; ++seed)
        {
            GenParams gp;  gp.style = Style::Original;  gp.chaos = 0.4f;  gp.rolls = 0.2f;  gp.reverse = 0.1f;  gp.phraseBars = 4;  gp.seed = seed;
            Pattern p;  generate (p, lp, gp, 0);
            int here = 0;
            for (int i = 0; i < p.numSteps; ++i)
            {
                const bool kept = p.steps[(size_t) i].slice == homeSlice (lp, i / 16, i % 16) && p.steps[(size_t) i].repeats == 1 && ! p.steps[(size_t) i].reverse;
                same += kept;  ++all;  here += ! kept;
                if (i < 14 && ! kept) firstBar = false;
                if (i % 16 == 0 && ! kept) anchored = false;
            }
            differing += here > 0;
        }
        std::printf ("      Original keeps %.0f%% of the steps, %d of 200 seeds change something\n", 100.0 * same / all, differing);
        CHECK (same > 0.85 * all && differing > 190, "Original changes a little, nearly every time");
        CHECK (firstBar && anchored, "and leaves the first bar and every downbeat alone");
    }

    // Stopping the transport fades out instead of cutting.
    {
        Engine e; e.prepare (48000.0); e.setLoop (&lp);
        GenParams gp; PlayParams pp;
        std::vector<float> L (4096), R (4096);
        e.process (L.data(), R.data(), 2048, 0.0, 174.0, true, gp, pp);
        e.process (L.data(), R.data(), 4096, 0.0, 174.0, false, gp, pp);
        bool silentAtEnd = true;
        for (int i = 2048; i < 4096; ++i) silentAtEnd = silentAtEnd && L[(size_t) i] == 0.0f;
        CHECK (std::abs (L[0]) > 0.0f && silentAtEnd, "stop fades the ringing hit then goes silent");
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
