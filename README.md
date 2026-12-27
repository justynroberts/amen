# Amen!

Auto DnB break chopper. Load a loop, it slices it, works out which slices are kicks, snares, hats and
ghost notes, then writes jungle-style edits for you: anchors held, fills shuffled, rolls and reverse
pickups placed where a person would put them in a 2, 4 or 8 bar phrase.

VST3, AU and standalone for macOS, VST3 for Windows. A Fintonlabs plugin. Version 0.2.

## Download

The easiest way is [Audio by Fintonlabs](https://github.com/justynroberts/audio-by-fintonlabs), which installs it and keeps it
up to date. Or take the signed disk image from [Releases](https://github.com/justynroberts/amen/releases/latest).

## Build

    ./build.sh

Needs Xcode command line tools and CMake 3.22 or later. JUCE 8.0.9 is downloaded on the first run.
The script runs the engine tests, builds a universal binary and copies the VST3 and AU into
`~/Library/Audio/Plug-Ins`. Rescan in your DAW afterwards.

Amen! is an instrument. Put it on a MIDI track and load a loop; it follows the host tempo and position.
PREVIEW free-runs it when the transport is stopped. The built-in break is only there to try things with, so it
sounds in PREVIEW and stays silent when the host plays. A file that won't load says why at the top right.

## Using it

| Control | What it does |
|---|---|
| Style | Amen and Jungle edit the break's own rhythm. Two-Step, Roller, Liquid, Neuro and Half-Time rebuild it on a kick and snare template. Breakcore has no anchors at all. |
| Chaos | How many steps get edited: swaps, stutters, doubles, cuts, pitch jumps. |
| Rolls | How often a bar ends in a roll that speeds up. Bigger at the end of the phrase. |
| Reverse | How often a reversed hit swells into an anchor. |
| Phrase | Length of the phrase. Edits are light at the top and heaviest in the last bar. |
| Seed and the dice | Every seed is a repeatable groove. The dice picks a new one. |
| Evolve | On: every pass through the phrase gets new edits over the same groove, and the same song position always gives the same result. Off: the phrase repeats exactly. |
| Pitch, Gate, Gain | Applied to every hit. |
| Loop bars, Slice grid, Slice at hits | How the loop is sliced. With Slice at hits on, there is one slice per drum hit, up to one per grid step; off cuts equal pieces. Auto finds the bars from the hits, the tempo in the file name if it has one, and the project tempo, and copes with silence or spare beats around the loop. |

The letters under the waveform are what each slice was classified as. Click one to change it (K, S, H, g).

Click a step in the grid to select it, then use the strip underneath to change its slice, reverse it,
repeat it, pitch it, tie it or cut it. An edited step is locked (orange corner) and survives every
regeneration until you unlock it. Right-click a step to unlock it.

Drag from DRAG AUDIO OUT into the DAW to get the current phrase as a WAV at the host tempo.

Hits are retriggered at the host tempo, not time-stretched, so a 140 bpm break at 174 keeps its pitch
and gets tighter, the way a sampler would do it. Slower than the original, each hit's tail is carried on
so there are no holes. The loop's own timing, swing included, is kept.

## Layout

    core/      the engine, no JUCE: slicing, classification, generator, playback
    plugin/    JUCE processor, editor and the 64 presets
    tests/     headless engine tests
    tools/     smoke test and screenshot tool for the plugin shell (-DAMEN_TOOLS=ON)

## Known limits in 0.2

- A project remembers the loop by file path. Move the file and it shows MISSING and stays silent until you load it again.
- 4/4 only.
- The built-in break is synthesised in code. No samples ship with the plugin.

## Credits

Built with JUCE (AGPLv3 unless you hold a commercial licence). Type is Fragment Mono (SIL Open Font
License, see `assets/FragmentMono-OFL.txt`). Icons are from Iconoir (MIT).
