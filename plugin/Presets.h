#pragma once
#include "AmenEngine.h"

struct AmenPreset
{
    const char* name;
    amen::Style style;
    float chaos, rolls, reverse;
    int phraseBars;
    float pitch, gate;
    bool evolve;
};

// The seed comes from the preset's position, so each one starts on its own groove.
inline const AmenPreset kPresets[] = {
    { "Straight Amen",       amen::Style::Amen,      0.00f, 0.00f, 0.00f, 2,  0, 1.0f, false },
    { "Amen Light Edits",    amen::Style::Amen,      0.20f, 0.30f, 0.10f, 4,  0, 1.0f, true },
    { "Amen Classic",        amen::Style::Amen,      0.35f, 0.50f, 0.20f, 4,  0, 1.0f, true },
    { "Amen 8 Bar Story",    amen::Style::Amen,      0.30f, 0.60f, 0.25f, 8,  0, 1.0f, true },
    { "Amen Tight",          amen::Style::Amen,      0.25f, 0.40f, 0.00f, 4,  0, 0.6f, true },
    { "Amen Pitched Down",   amen::Style::Amen,      0.30f, 0.50f, 0.20f, 4, -3, 1.0f, true },
    { "Amen Reverse Heavy",  amen::Style::Amen,      0.30f, 0.30f, 0.80f, 4,  0, 1.0f, true },
    { "Amen Roll Out",       amen::Style::Amen,      0.20f, 0.95f, 0.10f, 2,  0, 1.0f, true },

    { "Jungle Standard",     amen::Style::Jungle,    0.45f, 0.60f, 0.30f, 4,  0, 1.0f, true },
    { "Ragga Chops",         amen::Style::Jungle,    0.60f, 0.70f, 0.30f, 4,  0, 1.0f, true },
    { "Darkside",            amen::Style::Jungle,    0.50f, 0.50f, 0.50f, 8, -2, 1.0f, true },
    { "Hardcore 93",         amen::Style::Jungle,    0.55f, 0.80f, 0.20f, 2,  2, 1.0f, true },
    { "Jungle Tearout",      amen::Style::Jungle,    0.80f, 0.90f, 0.40f, 4,  0, 1.0f, true },
    { "Slow Burner",         amen::Style::Jungle,    0.30f, 0.40f, 0.40f, 8,  0, 1.0f, true },
    { "Choppage",            amen::Style::Jungle,    0.70f, 0.50f, 0.20f, 4,  0, 0.7f, true },
    { "Timestretch Era",     amen::Style::Jungle,    0.50f, 0.70f, 0.60f, 4, -5, 1.0f, true },

    { "Two-Step Clean",      amen::Style::TwoStep,   0.10f, 0.20f, 0.00f, 4,  0, 1.0f, true },
    { "Two-Step Driver",     amen::Style::TwoStep,   0.30f, 0.40f, 0.10f, 4,  0, 1.0f, true },
    { "Two-Step Fills",      amen::Style::TwoStep,   0.35f, 0.80f, 0.20f, 4,  0, 1.0f, true },
    { "Two-Step Skip",       amen::Style::TwoStep,   0.60f, 0.40f, 0.20f, 4,  0, 1.0f, true },
    { "Dancefloor",          amen::Style::TwoStep,   0.25f, 0.60f, 0.30f, 8,  0, 1.0f, true },
    { "Jump Up",             amen::Style::TwoStep,   0.50f, 0.70f, 0.10f, 2,  0, 1.0f, true },
    { "Two-Step Tight",      amen::Style::TwoStep,   0.20f, 0.30f, 0.00f, 4,  0, 0.5f, true },
    { "Two-Step Reverse",    amen::Style::TwoStep,   0.25f, 0.30f, 0.80f, 4,  0, 1.0f, true },

    { "Roller Basic",        amen::Style::Roller,    0.15f, 0.30f, 0.10f, 4,  0, 1.0f, true },
    { "Deep Roller",         amen::Style::Roller,    0.25f, 0.30f, 0.30f, 8, -2, 1.0f, true },
    { "Ghost Notes",         amen::Style::Roller,    0.35f, 0.40f, 0.20f, 4,  0, 1.0f, true },
    { "Rolling Thunder",     amen::Style::Roller,    0.40f, 0.80f, 0.20f, 4,  0, 1.0f, true },
    { "Minimal Roller",      amen::Style::Roller,    0.05f, 0.15f, 0.00f, 8,  0, 1.0f, true },
    { "Tech Roller",         amen::Style::Roller,    0.45f, 0.50f, 0.10f, 4,  0, 0.6f, true },
    { "Roller Switch",       amen::Style::Roller,    0.60f, 0.60f, 0.30f, 4,  0, 1.0f, true },
    { "Midnight Roller",     amen::Style::Roller,    0.30f, 0.40f, 0.50f, 8, -3, 1.0f, true },

    { "Liquid Smooth",       amen::Style::Liquid,    0.10f, 0.20f, 0.30f, 8,  0, 1.0f, true },
    { "Liquid Flow",         amen::Style::Liquid,    0.25f, 0.30f, 0.40f, 4,  0, 1.0f, true },
    { "Soul Break",          amen::Style::Liquid,    0.30f, 0.40f, 0.50f, 8,  0, 1.0f, true },
    { "Liquid Fills",        amen::Style::Liquid,    0.30f, 0.70f, 0.30f, 4,  0, 1.0f, true },
    { "Sunrise",             amen::Style::Liquid,    0.15f, 0.30f, 0.60f, 8,  2, 1.0f, true },
    { "Liquid Reverse",      amen::Style::Liquid,    0.20f, 0.20f, 0.90f, 4,  0, 1.0f, true },
    { "Late Night",          amen::Style::Liquid,    0.20f, 0.30f, 0.40f, 8, -2, 1.0f, true },
    { "Liquid Busy",         amen::Style::Liquid,    0.50f, 0.50f, 0.40f, 4,  0, 1.0f, true },

    { "Neuro Standard",      amen::Style::Neuro,     0.40f, 0.60f, 0.20f, 4,  0, 1.0f, true },
    { "Neuro Stutter",       amen::Style::Neuro,     0.70f, 0.70f, 0.20f, 4,  0, 0.6f, true },
    { "Machine Gun",         amen::Style::Neuro,     0.50f, 1.00f, 0.10f, 2,  0, 1.0f, true },
    { "Neuro Tech",          amen::Style::Neuro,     0.50f, 0.50f, 0.30f, 4,  0, 0.5f, true },
    { "Glitch Over",         amen::Style::Neuro,     0.80f, 0.60f, 0.40f, 4,  0, 1.0f, true },
    { "Downward Spiral",     amen::Style::Neuro,     0.60f, 0.90f, 0.30f, 4, -2, 1.0f, true },
    { "Neuro Minimal",       amen::Style::Neuro,     0.20f, 0.30f, 0.10f, 8,  0, 1.0f, true },
    { "Neuro Tearout",       amen::Style::Neuro,     0.90f, 0.90f, 0.50f, 4,  0, 1.0f, true },

    { "Half-Time Basic",     amen::Style::HalfTime,  0.15f, 0.30f, 0.30f, 4,  0, 1.0f, true },
    { "Half-Time Heavy",     amen::Style::HalfTime,  0.30f, 0.50f, 0.40f, 4, -4, 1.0f, true },
    { "Autonomic",           amen::Style::HalfTime,  0.35f, 0.30f, 0.60f, 8,  0, 1.0f, true },
    { "Half-Time Fills",     amen::Style::HalfTime,  0.40f, 0.80f, 0.30f, 4,  0, 1.0f, true },
    { "Slow Motion",         amen::Style::HalfTime,  0.20f, 0.40f, 0.80f, 8, -7, 1.0f, true },
    { "Half-Time Glitch",    amen::Style::HalfTime,  0.70f, 0.60f, 0.40f, 4,  0, 1.0f, true },
    { "Trap Door",           amen::Style::HalfTime,  0.50f, 0.90f, 0.20f, 2,  0, 1.0f, true },
    { "Half-Time Sparse",    amen::Style::HalfTime,  0.05f, 0.10f, 0.20f, 8,  0, 0.7f, true },

    { "Breakcore Mild",      amen::Style::Breakcore, 0.25f, 0.40f, 0.30f, 4,  0, 1.0f, true },
    { "Breakcore Standard",  amen::Style::Breakcore, 0.45f, 0.60f, 0.40f, 4,  0, 1.0f, true },
    { "Mash Up",             amen::Style::Breakcore, 0.70f, 0.80f, 0.50f, 2,  0, 1.0f, true },
    { "Total Carnage",       amen::Style::Breakcore, 1.00f, 1.00f, 0.60f, 2,  0, 1.0f, true },
    { "Drill",               amen::Style::Breakcore, 0.60f, 1.00f, 0.20f, 1,  0, 1.0f, true },
    { "Speedcore Fill",      amen::Style::Breakcore, 0.80f, 0.90f, 0.30f, 1,  5, 1.0f, true },
    { "Broken Machine",      amen::Style::Breakcore, 0.70f, 0.50f, 0.80f, 4,  0, 0.5f, true },
    { "Evolving Chaos",      amen::Style::Breakcore, 0.55f, 0.70f, 0.50f, 8,  0, 1.0f, true },

    // The loop as it was played, with small changes. Add to the end only: projects save the number.
    { "Just the Loop",       amen::Style::Original,  0.00f, 0.00f, 0.00f, 4,  0, 1.0f, false },
    { "One Small Change",    amen::Style::Original,  0.15f, 0.00f, 0.00f, 4,  0, 1.0f, true },
    { "Close to Home",       amen::Style::Original,  0.30f, 0.15f, 0.00f, 4,  0, 1.0f, true },
    { "Light Touch",         amen::Style::Original,  0.40f, 0.20f, 0.10f, 4,  0, 1.0f, true },
    { "Another Take",        amen::Style::Original,  0.55f, 0.20f, 0.00f, 4,  0, 1.0f, true },
    { "Drummer's Choice",    amen::Style::Original,  0.70f, 0.30f, 0.10f, 4,  0, 1.0f, true },
    { "Long and Loose",      amen::Style::Original,  0.45f, 0.30f, 0.15f, 8,  0, 1.0f, true },
    { "Two Bar Answer",      amen::Style::Original,  0.50f, 0.25f, 0.00f, 2,  0, 1.0f, true },
    { "Same Every Time",     amen::Style::Original,  0.40f, 0.20f, 0.00f, 4,  0, 1.0f, false },
    { "Fill at the End",     amen::Style::Original,  0.25f, 0.90f, 0.00f, 4,  0, 1.0f, true },
    { "Quiet Turnaround",    amen::Style::Original,  0.30f, 0.10f, 0.50f, 8,  0, 1.0f, true },
    { "Busy Hands",          amen::Style::Original,  1.00f, 0.40f, 0.10f, 4,  0, 1.0f, true },
};

inline constexpr int kNumPresets = (int) (sizeof (kPresets) / sizeof (kPresets[0]));
inline constexpr int kFirstPreset = 66;   // what a new Amen! opens with: Close to Home
inline int presetSeed (int index) { return (index * 37 + 11) % 1000; }
