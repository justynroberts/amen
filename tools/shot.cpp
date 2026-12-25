// Headless smoke test for the plugin shell, plus screenshots of both themes.
//   AmenShot <output-dir>
#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "Presets.h"

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("%s  %s\n", ok ? "ok  " : "FAIL", what);
    if (! ok) ++failures;
}

static double run (AmenProcessor& p, int blocks, bool& finite)
{
    juce::AudioBuffer<float> buf (2, 512);
    juce::MidiBuffer midi;
    double sum = 0;
    for (int b = 0; b < blocks; ++b)
    {
        buf.clear();
        p.processBlock (buf, midi);
        for (int i = 0; i < 512; ++i)
        {
            const float v = buf.getSample (0, i);
            finite = finite && std::isfinite (v);
            sum += v * v;
        }
    }
    return std::sqrt (sum / (blocks * 512.0));
}

static void shot (AmenProcessor& p, const juce::File& file)
{
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    const auto image = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    file.deleteFile();
    juce::FileOutputStream out (file);
    juce::PNGImageFormat().writeImageToStream (image, out);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File outDir (argc > 1 ? juce::String (argv[1]) : juce::String ("/tmp"));

    AmenProcessor p;
    p.setPlayConfigDetails (0, 2, 48000.0, 512);
    p.prepareToPlay (48000.0, 512);

    bool finite = true;
    check (run (p, 50, finite) == 0.0, "silent while the transport is stopped");
    p.preview = true;
    check (run (p, 400, finite) > 0.02 && finite, "plays the built-in break in preview");

    bool allLoud = true;
    for (int i = 0; i < kNumPresets; ++i)
    {
        p.applyPreset (i);
        allLoud = allLoud && run (p, 60, finite) > 0.01;
    }
    check (allLoud && finite, "all presets make finite sound");

    // state round trip
    p.applyPreset (20);
    amen::Step mine; mine.slice = 5; mine.reverse = true; mine.repeats = 3; mine.pitch = -7.0f;
    p.editStep (9, mine);
    p.setLoopSettings (2, 16, false);
    p.setSliceKind (6, amen::Kind::Snare);
    run (p, 4, finite);
    juce::MemoryBlock state;
    p.getStateInformation (state);

    AmenProcessor q;
    q.setPlayConfigDetails (0, 2, 48000.0, 512);
    q.prepareToPlay (48000.0, 512);
    q.setStateInformation (state.getData(), (int) state.getSize());
    q.preview = true;
    run (q, 4, finite);
    amen::Pattern pat;
    q.patternSnapshot (pat);
    const auto same = [&] (const char* id) { return std::abs (p.apvts.getRawParameterValue (id)->load() - q.apvts.getRawParameterValue (id)->load()) < 1.0e-4f; };
    check (same ("style") && same ("chaos") && same ("rolls") && same ("seed") && same ("phrase"), "parameters survive save and load");
    check (pat.steps[9].locked && pat.steps[9].slice == 5 && pat.steps[9].reverse && pat.steps[9].repeats == 3 && pat.steps[9].pitch == -7.0f, "edited step survives save and load");
    check (q.loopForUi()->slices[6].kind == amen::Kind::Snare, "slice kind override survives save and load");
    check (! q.loopSnapSetting() && q.loopBarsSetting() == 2 && q.presetIndex() == 20, "loop settings and preset survive save and load");

    // drag-out render, then load it back in as a loop
    const auto rendered = p.renderPhraseToFile();
    check (rendered.existsAsFile() && rendered.getSize() > 100000, "phrase renders to a WAV");
    check (q.loadFile (rendered) && q.loopForUi()->numSlices > 0, "a WAV loads back in and slices");
    check (run (q, 100, finite) > 0.01 && finite, "the loaded WAV plays");
    q.loadDemo();

    p.setLoopSettings (0, 16, true);
    p.applyPreset (9);
    p.editStep (21, mine);
    run (p, 37, finite);
    shot (p, outDir.getChildFile ("amen-dark.png"));
    p.darkTheme = false;
    shot (p, outDir.getChildFile ("amen-light.png"));

    std::printf ("\n%s\n", failures == 0 ? "ALL PASSED" : "FAILED");
    return failures == 0 ? 0 : 1;
}
