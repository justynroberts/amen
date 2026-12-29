# Amen!

Auto DnB break chopper. Load a loop, it slices it, works out which slices are kicks, snares, hats and
ghost notes, then writes jungle-style edits for you: anchors held, fills shuffled, rolls and reverse
pickups placed where a person would put them in a 2, 4 or 8 bar phrase.

VST3, AU, CLAP and standalone for macOS, VST3 and CLAP for Windows. A Fintonlabs plugin. Version 0.3.

## Quick start

1. Install it with [Audio by Fintonlabs](https://github.com/justynroberts/audio-by-fintonlabs/releases/latest) (Mac and Windows), or take the disk image from this repo's releases. Then quit and reopen your music software so it sees the plug-in.
2. Put Amen! on a MIDI or instrument track. It needs no notes: it plays along with the host's transport.
3. Press PREVIEW to hear the built-in break. PREVIEW runs the plug-in at the project tempo while the host is stopped. The built-in break is only for trying things out, so it stays silent when you press the host's Play with PREVIEW off.
4. Load your own loop: press LOAD, or drop the file onto the window (WAV, AIFF, FLAC, MP3 or OGG, no longer than a minute). The top right shows its name, tempo, bars and slices, or says why it was not loaded.
5. Press Play in the host. Your loop follows the host's tempo and song position, with no need for PREVIEW.
6. Click the preset name at the top (a new Amen! opens on Close to Home) and choose Jungle, then Jungle Standard. The < and > buttons step through the presets. A preset changes the edits, not the loop.
7. Style picks the kind of edit, Chaos sets how many steps get changed, and Rolls sets how often a bar ends in a roll. The dice beside Seed gives a new variation with the same settings.
8. If the tempo or number of bars at the top right looks wrong, set Loop bars by hand in place of auto.

The rest of this README covers every control, editing single steps and dragging the result out as audio.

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
| Style | Original plays your loop as it is, with one or two small changes in a bar: another take of the same drum, a beat from another bar, a doubled or missing hat, a soft extra snare. Amen and Jungle edit the break's own rhythm. Two-Step, Roller, Liquid, Neuro and Half-Time rebuild it on a kick and snare template. Breakcore has no anchors at all. |
| Chaos | How many steps get edited: swaps, stutters, doubles, cuts, pitch jumps. |
| Rolls | How often a bar ends in a roll that speeds up. Bigger at the end of the phrase. |
| Reverse | How often a reversed hit swells into an anchor. |
| Phrase | Length of the phrase. Edits are light at the top and heaviest in the last bar. |
| Seed and the dice | Every seed is a repeatable groove. The dice picks a new one. |
| Evolve | On: every pass through the phrase gets new edits over the same groove, and the same song position always gives the same result. Off: the phrase repeats exactly. |
| Pitch, Gate, Gain | Applied to every hit. |
| Loop bars, Slice grid, Slice at hits | How the loop is sliced. With Slice at hits on, there is one slice per drum hit, up to one per grid step; off cuts equal pieces. Auto follows the drummer from beat to beat, so it copes with a tempo that drifts, odd numbers of bars, and silence or spare beats around the loop. It also uses the tempo in the file name if there is one, and the project tempo: a 95 bpm break in a 174 project is read as 190. Choose the bars by hand if it gets it wrong. |

The letters under the waveform are what each slice was classified as. Click one to change it (K, S, H, g).

Click a step in the grid to select it, then use the strip underneath to change its slice, reverse it,
repeat it, pitch it, tie it or cut it. An edited step is locked (orange corner) and survives every
regeneration until you unlock it. Right-click a step to unlock it.

Drag from DRAG AUDIO OUT into the DAW to get the current phrase as a WAV at the host tempo.

Hits are retriggered at the host tempo, not time-stretched, so a 140 bpm break at 174 keeps its pitch
and gets tighter, the way a sampler would do it. Slower than the original, each hit's tail is carried on
so there are no holes. Swing is kept, and a drummer's drift is evened out to the project's tempo. When two drums
fall inside one step, the second is moved to the project's tempo too, and left out when the slice is used elsewhere.

Projects saved before 0.3 keep the slices they had. Load the loop again to have it read the new way.

## Layout

    core/      the engine, no JUCE: slicing, classification, generator, playback
    plugin/    JUCE processor, editor and the 76 presets
    tests/     headless engine tests
    tools/     smoke test and screenshot tool for the plugin shell (-DAMEN_TOOLS=ON)

## Known limits in 0.3

- A project remembers the loop by file path. Move the file and it shows MISSING and stays silent until you load it again.
- 4/4 only.
- The built-in break is synthesised in code. No samples ship with the plugin.

## Credits

Amen!'s own code is under the MIT licence (`LICENSE`). Built with JUCE (AGPLv3 unless you hold a commercial licence). Type is Fragment Mono (SIL Open Font
License, see `assets/FragmentMono-OFL.txt`). Icons are from Iconoir (MIT).
