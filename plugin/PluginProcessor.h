#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_audio_utils/juce_audio_utils.h>

#include "AmenEngine.h"
#include "Presets.h"

class AmenProcessor : public juce::AudioProcessor
{
public:
    AmenProcessor();
    ~AmenProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Amen!"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    // Presets live in the plugin's own browser. Exposing them as host programs lets some
    // hosts overwrite a saved state with program 0 on load.
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    //==========================================================================
    // Message thread API, used by the editor.
    void applyPreset (int index);
    int presetIndex() const { return currentProgram; }
    bool loadFile (const juce::File&);
    void loadDemo();
    void setLoopSettings (int bars, int gridPerBar, bool snap);
    int loopBarsSetting() const  { return barsSetting; }
    int loopGridSetting() const  { return gridSetting; }
    bool loopSnapSetting() const { return snapSetting; }
    juce::String loopName() const { return loopFile == juce::File() ? juce::String ("built-in break") : loopFile.getFileName(); }
    juce::String missingFile() const { return missing; }
    juce::String loadProblem() const { return problem; }    // why the last file was refused, or empty
    bool isBuiltIn() const           { return loopFile == juce::File(); }
    std::shared_ptr<amen::Loop> loopForUi() const { return uiLoop; }

    void editStep (int index, const amen::Step&);   // writes and locks the step
    void unlockStep (int index);
    void unlockAll();
    void setSliceKind (int slice, amen::Kind);

    bool patternSnapshot (amen::Pattern& p) const { return engine.snapshot (p); }
    uint32_t patternVersion() const { return engine.patternVersion(); }
    int playingStep() const  { return engine.playingStep(); }
    int playingSlice() const { return engine.playingSlice(); }
    double tempo() const     { return lastBpm.load(); }

    // Renders the current phrase to a WAV in the temp folder. Returns an empty File on failure.
    juce::File renderPhraseToFile();

    std::atomic<bool> preview { false };
    bool darkTheme = true;
    juce::AudioProcessorValueTreeState apvts;

private:
    struct Edit
    {
        enum Type { SetStep, UnlockStep, UnlockAll, SetKind } type = SetStep;
        int index = 0;
        amen::Step step;
        amen::Kind kind = amen::Kind::Ghost;
    };

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    void pushEdit (const Edit&);
    void reanalyse (bool keepKinds);
    void publish (std::shared_ptr<amen::Loop>);
    amen::GenParams genParams() const;
    amen::PlayParams playParams() const;

    amen::Engine engine;

    // Loop hand-off. The message thread builds a Loop and parks it in `incoming`; the audio
    // thread swaps it in under a try-lock, which leaves the old one parked for the message
    // thread to free.
    std::shared_ptr<amen::Loop> uiLoop, incoming, current;
    juce::SpinLock loopLock;
    std::atomic<bool> hasIncoming { false };

    std::vector<float> srcL, srcR;
    double srcRate = 44100.0;
    juce::File loopFile;
    juce::String missing, problem;
    int barsSetting = 0, gridSetting = 16;
    bool snapSetting = true;
    int barsFound = 0;                // what "auto" settled on, saved so a project always reopens the same
    double namedBpm = 0.0;            // tempo from the file's name or tags, 0 if it has none
    std::atomic<bool> hostTempoKnown { false };
    std::vector<int> kindOverrides;   // -1 = as classified

    juce::AbstractFifo fifo { 512 };
    std::array<Edit, 512> edits;

    std::atomic<float>* pStyle = nullptr; std::atomic<float>* pChaos = nullptr; std::atomic<float>* pRolls = nullptr;
    std::atomic<float>* pReverse = nullptr; std::atomic<float>* pPhrase = nullptr; std::atomic<float>* pSeed = nullptr;
    std::atomic<float>* pEvolve = nullptr; std::atomic<float>* pPitch = nullptr; std::atomic<float>* pGate = nullptr;
    std::atomic<float>* pGain = nullptr;

    std::atomic<double> lastBpm { 174.0 };
    double previewPpq = 0.0;
    double hostRate = 44100.0;
    int currentProgram = kFirstPreset;
    std::vector<double> beatsFound;   // the beats of the loop as first found, saved with the project
    bool followBeats = true;          // off for projects from before 0.3, so they keep their slices

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmenProcessor)
};
