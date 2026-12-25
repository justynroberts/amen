// A synthesised two-bar break, so Amen! makes sound before you load anything.
// It is built from sine sweeps and filtered noise. It is not a sample of any record.
#pragma once

#include "AmenEngine.h"

namespace amen
{

inline void makeDemoBreak (Loop& lp, double bpm = 165.0)
{
    const double rate = 44100.0;
    const int bars = 2;
    const int len = (int) std::lround (bars * 240.0 / bpm * rate);
    const double step = (double) len / (bars * 16);

    std::vector<float> mono ((size_t) len, 0.0f);
    Rng noise (20261225);
    const auto white = [&] { return noise.uni() * 2.0f - 1.0f; };

    const auto kick = [&] (int at, float amp)
    {
        double phase = 0;
        for (int i = 0; i < (int) (0.22 * rate) && at + i < len; ++i)
        {
            const double t = i / rate;
            phase += 6.283185307 * (48.0 + 120.0 * std::exp (-t / 0.018)) / rate;
            const float click = i < 40 ? 0.5f * white() * (1.0f - (float) i / 40.0f) : 0.0f;
            mono[(size_t) (at + i)] += amp * ((float) (std::sin (phase) * std::exp (-t / 0.1)) + click);
        }
    };
    const auto snare = [&] (int at, float amp)
    {
        float lpState = 0;
        for (int i = 0; i < (int) (0.2 * rate) && at + i < len; ++i)
        {
            const double t = i / rate;
            const float n = white();
            lpState += 0.12f * (n - lpState);
            const float body = (float) ((std::sin (6.283185307 * 187.0 * t) + 0.6 * std::sin (6.283185307 * 331.0 * t)) * std::exp (-t / 0.045));
            mono[(size_t) (at + i)] += amp * (0.45f * body + 0.8f * (n - 0.7f * lpState) * (float) std::exp (-t / 0.07));
        }
    };
    const auto hat = [&] (int at, float amp, double decay)
    {
        float lpState = 0;
        for (int i = 0; i < (int) (decay * 5.0 * rate) && at + i < len; ++i)
        {
            const float n = white();
            lpState += 0.6f * (n - lpState);
            mono[(size_t) (at + i)] += amp * (n - lpState) * (float) std::exp (-(i / rate) / decay);
        }
    };

    //                  1 . . . 2 . . . 3 . . . 4 . . .
    const char* k[] = { "x.x.......xx....", "x.x......x.x...." };
    const char* s[] = { "....X..o.o..X..o", "....X..o....X.oX" };
    const char* h[] = { "x.x.x.x.x.x.x.x.", "x.x.x.x.x.O.x.x." };

    for (int b = 0; b < bars; ++b)
    {
        for (int i = 0; i < 16; ++i)
        {
            const int swing = (i % 2 == 1) ? (int) (0.06 * step) : 0;
            const int at = (int) ((b * 16 + i) * step) + swing;
            if (k[b][i] == 'x') kick (at, 0.9f);
            if (s[b][i] == 'X') snare (at, 0.8f);
            if (s[b][i] == 'o') snare (at, 0.22f);
            if (h[b][i] == 'x') hat (at, 0.3f, 0.018);
            if (h[b][i] == 'O') hat (at, 0.35f, 0.07);
        }
    }

    lp.L.resize ((size_t) len);
    lp.R.resize ((size_t) len);
    for (int i = 0; i < len; ++i)
    {
        const float y = std::tanh (1.4f * mono[(size_t) i]) * 0.8f;
        lp.L[(size_t) i] = y;
        lp.R[(size_t) i] = y;
    }
    lp.rate = rate;
    lp.bars = bars;
}

} // namespace amen
