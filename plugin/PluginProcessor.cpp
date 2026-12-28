#include "PluginProcessor.h"

#include "DemoBreak.h"
#include "PluginEditor.h"
#include "Presets.h"

namespace
{
const int kPhraseChoices[] = { 1, 2, 4, 8 };

juce::StringArray styleNames()
{
    juce::StringArray names;
    for (int i = 0; i < (int) amen::Style::Count; ++i)
        names.add (amen::styleDef ((amen::Style) i).name);
    return names;
}

// "amen-break_175bpm.wav", "Break 90 BPM", or the tempo an ACID-style WAV carries inside.
double tempoFromFile (const juce::File& file, const juce::AudioFormatReader& reader)
{
    const auto plausible = [] (double bpm) { return bpm >= 40.0 && bpm <= 260.0 ? bpm : 0.0; };
    const auto name = file.getFileNameWithoutExtension().toLowerCase();
    for (int at = name.indexOf ("bpm"); at > 0; at = name.indexOf (at + 3, "bpm"))
    {
        const auto before = name.substring (0, at).trimCharactersAtEnd (" _-");
        const auto digits = before.substring (before.trimCharactersAtEnd ("0123456789.").length());
        if (const double bpm = plausible (digits.getDoubleValue()); bpm > 0.0) return bpm;
    }
    return plausible (reader.metadataValues.getValue (juce::WavAudioFormat::acidTempo, "0").getDoubleValue());
}

// Version 0.1 cut every loop into equal steps and guessed its bars from the length alone.
int barsInVersion1 (double seconds)
{
    int best = 1;
    for (int b : { 2, 4, 8 })
        if (std::abs (std::log2 (b * 240.0 / seconds / 140.0)) < std::abs (std::log2 (best * 240.0 / seconds / 140.0))) best = b;
    return best;
}
}

juce::AudioProcessorValueTreeState::ParameterLayout AmenProcessor::createLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    const auto percent = AudioParameterFloatAttributes()
                             .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v * 100.0f)); })
                             .withValueFromStringFunction ([] (const String& s) { return s.getFloatValue() / 100.0f; });

    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "style", 1 }, "Style", styleNames(), (int) kPresets[kFirstPreset].style));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "chaos", 1 }, "Chaos", NormalisableRange<float> (0.0f, 1.0f, 0.01f), kPresets[kFirstPreset].chaos, percent));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "rolls", 1 }, "Rolls", NormalisableRange<float> (0.0f, 1.0f, 0.01f), kPresets[kFirstPreset].rolls, percent));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "reverse", 1 }, "Reverse", NormalisableRange<float> (0.0f, 1.0f, 0.01f), kPresets[kFirstPreset].reverse, percent));
    layout.add (std::make_unique<AudioParameterChoice> (ParameterID { "phrase", 1 }, "Phrase", StringArray { "1 bar", "2 bars", "4 bars", "8 bars" }, 2));
    layout.add (std::make_unique<AudioParameterInt> (ParameterID { "seed", 1 }, "Seed", 0, 999, presetSeed (kFirstPreset)));
    layout.add (std::make_unique<AudioParameterBool> (ParameterID { "evolve", 1 }, "Evolve", true));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "pitch", 1 }, "Pitch", NormalisableRange<float> (-12.0f, 12.0f, 1.0f), 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return (v > 0 ? "+" : "") + String (roundToInt (v)) + " st"; })));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "gate", 1 }, "Gate", NormalisableRange<float> (0.1f, 1.0f, 0.01f), 1.0f, percent));
    layout.add (std::make_unique<AudioParameterFloat> (ParameterID { "gain", 1 }, "Gain", NormalisableRange<float> (-24.0f, 6.0f, 0.1f), 0.0f,
                                                       AudioParameterFloatAttributes().withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; })));
    return layout;
}

AmenProcessor::AmenProcessor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    pStyle = apvts.getRawParameterValue ("style");     pChaos = apvts.getRawParameterValue ("chaos");
    pRolls = apvts.getRawParameterValue ("rolls");     pReverse = apvts.getRawParameterValue ("reverse");
    pPhrase = apvts.getRawParameterValue ("phrase");   pSeed = apvts.getRawParameterValue ("seed");
    pEvolve = apvts.getRawParameterValue ("evolve");   pPitch = apvts.getRawParameterValue ("pitch");
    pGate = apvts.getRawParameterValue ("gate");       pGain = apvts.getRawParameterValue ("gain");

    // A standalone app has no transport, so it free-runs from the start.
    preview = wrapperType == wrapperType_Standalone;
    loadDemo();
}

//==============================================================================
amen::GenParams AmenProcessor::genParams() const
{
    amen::GenParams gp;
    gp.style = (amen::Style) juce::jlimit (0, (int) amen::Style::Count - 1, juce::roundToInt (pStyle->load()));
    gp.chaos = pChaos->load();
    gp.rolls = pRolls->load();
    gp.reverse = pReverse->load();
    gp.phraseBars = kPhraseChoices[juce::jlimit (0, 3, juce::roundToInt (pPhrase->load()))];
    gp.seed = juce::roundToInt (pSeed->load());
    gp.evolve = pEvolve->load() > 0.5f;
    return gp;
}

amen::PlayParams AmenProcessor::playParams() const
{
    amen::PlayParams pp;
    pp.pitch = pPitch->load();
    pp.gate = pGate->load();
    pp.gain = juce::Decibels::decibelsToGain (pGain->load());
    return pp;
}

void AmenProcessor::prepareToPlay (double sampleRate, int)
{
    hostRate = sampleRate;
    engine.prepare (sampleRate);
    previewPpq = 0.0;
}

bool AmenProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void AmenProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    midi.clear();
    const int n = buffer.getNumSamples();

    if (hasIncoming.load (std::memory_order_acquire))
    {
        const juce::SpinLock::ScopedTryLockType lock (loopLock);
        if (lock.isLocked())
        {
            std::swap (current, incoming);
            hasIncoming.store (false, std::memory_order_release);
            engine.setLoop (current.get());
        }
    }

    {
        const auto scope = fifo.read (fifo.getNumReady());
        scope.forEach ([this] (int i)
        {
            const Edit& e = edits[(size_t) i];
            switch (e.type)
            {
                case Edit::SetStep:     engine.setStep (e.index, e.step); break;
                case Edit::UnlockStep:  engine.unlockStep (e.index); break;
                case Edit::UnlockAll:   engine.unlockAll(); break;
                case Edit::SetKind:     engine.setKind (e.index, e.kind); break;
            }
        });
    }

    bool playing = false;
    double ppq = 0.0, bpm = lastBpm.load (std::memory_order_relaxed);
    if (auto* head = getPlayHead())
    {
        if (const auto pos = head->getPosition())
        {
            playing = pos->getIsPlaying();
            if (const auto q = pos->getPpqPosition()) ppq = *q;
            if (const auto b = pos->getBpm(); b && *b > 20.0) { bpm = *b; hostTempoKnown.store (true, std::memory_order_relaxed); }
        }
    }
    lastBpm.store (bpm, std::memory_order_relaxed);

    // The built-in break is there to try the plugin with, so it only sounds in Preview. The host's
    // play button plays what the player loaded.
    if (playing && current != nullptr && current->builtIn && ! preview.load (std::memory_order_relaxed))
        playing = false;
    else if (! playing && preview.load (std::memory_order_relaxed))
    {
        playing = true;
        ppq = previewPpq;
        previewPpq += n * bpm / (60.0 * hostRate);
    }
    else
    {
        previewPpq = 0.0;
    }

    if (buffer.getNumChannels() < 2)
    {
        buffer.clear();
        return;
    }

    engine.process (buffer.getWritePointer (0), buffer.getWritePointer (1), n, ppq, bpm, playing, genParams(), playParams());
    for (int ch = 2; ch < buffer.getNumChannels(); ++ch)
        buffer.clear (ch, 0, n);
}

//==============================================================================
void AmenProcessor::pushEdit (const Edit& e)
{
    const auto scope = fifo.write (1);
    if (scope.blockSize1 > 0)       edits[(size_t) scope.startIndex1] = e;
    else if (scope.blockSize2 > 0)  edits[(size_t) scope.startIndex2] = e;
}

void AmenProcessor::editStep (int index, const amen::Step& s)
{
    Edit e; e.type = Edit::SetStep; e.index = index; e.step = s;
    pushEdit (e);
}

void AmenProcessor::unlockStep (int index)
{
    Edit e; e.type = Edit::UnlockStep; e.index = index;
    pushEdit (e);
}

void AmenProcessor::unlockAll()
{
    Edit e; e.type = Edit::UnlockAll;
    pushEdit (e);
}

void AmenProcessor::setSliceKind (int slice, amen::Kind k)
{
    if (uiLoop == nullptr || slice < 0 || slice >= uiLoop->numSlices) return;
    kindOverrides.resize ((size_t) uiLoop->numSlices, -1);
    kindOverrides[(size_t) slice] = (int) k;
    Edit e; e.type = Edit::SetKind; e.index = slice; e.kind = k;
    pushEdit (e);
}

void AmenProcessor::publish (std::shared_ptr<amen::Loop> loop)
{
    uiLoop = loop;
    const juce::SpinLock::ScopedLockType lock (loopLock);
    incoming = std::move (loop);          // frees whatever the audio thread left parked here
    hasIncoming.store (true, std::memory_order_release);
}

void AmenProcessor::reanalyse (bool keepKinds)
{
    auto loop = std::make_shared<amen::Loop>();
    loop->L = srcL;
    loop->R = srcR;
    loop->rate = srcRate;
    loop->builtIn = loopFile == juce::File();
    amen::analyse (*loop, barsSetting > 0 ? barsSetting : barsFound, gridSetting, snapSetting,
                   hostTempoKnown.load (std::memory_order_relaxed) ? tempo() : 0.0, namedBpm,
                   beatsFound.empty() ? nullptr : &beatsFound, followBeats);
    barsFound = loop->bars;
    beatsFound = loop->beats;
    if (followBeats && beatsFound.empty() && loop->numSlices > 0)      // dead even: remembered all the same
        for (int i = 0; i <= loop->bars * 4; ++i) beatsFound.push_back (loop->timeOf (i * 4.0));

    if (keepKinds && (int) kindOverrides.size() == loop->numSlices)
    {
        for (int i = 0; i < loop->numSlices; ++i)
            if (kindOverrides[(size_t) i] >= 0)
                loop->slices[(size_t) i].kind = (amen::Kind) juce::jlimit (0, 3, kindOverrides[(size_t) i]);
    }
    else
    {
        kindOverrides.assign ((size_t) loop->numSlices, -1);
    }
    publish (std::move (loop));
}

void AmenProcessor::loadDemo()
{
    amen::Loop demo;
    amen::makeDemoBreak (demo);
    srcL = std::move (demo.L);
    srcR = std::move (demo.R);
    srcRate = demo.rate;
    loopFile = juce::File();
    namedBpm = 0.0;
    barsFound = 0;
    beatsFound.clear();
    followBeats = true;
    reanalyse (false);
}

bool AmenProcessor::loadFile (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));
    const auto refuse = [&] (const char* why) { problem = file.getFileName() + " " + why; return false; };
    if (reader == nullptr || reader->sampleRate <= 0.0)
        return refuse (file.existsAsFile() ? "can't be read as audio" : "is missing");
    if (reader->lengthInSamples < 256)
        return refuse ("is empty");
    if ((double) reader->lengthInSamples / reader->sampleRate > 60.0)   // a loop, not a track
        return refuse ("is over a minute long");

    const int len = (int) reader->lengthInSamples;
    juce::AudioBuffer<float> buf (2, len);
    reader->read (&buf, 0, len, 0, true, true);
    if (reader->numChannels < 2)
        buf.copyFrom (1, 0, buf, 0, 0, len);

    srcL.assign (buf.getReadPointer (0), buf.getReadPointer (0) + len);
    srcR.assign (buf.getReadPointer (1), buf.getReadPointer (1) + len);
    srcRate = reader->sampleRate;
    loopFile = file;
    namedBpm = tempoFromFile (file, *reader);
    barsFound = 0;
    beatsFound.clear();
    followBeats = true;
    missing.clear();
    problem.clear();
    unlockAll();
    reanalyse (false);
    return true;
}

void AmenProcessor::setLoopSettings (int bars, int gridPerBar, bool snap)
{
    if (bars == barsSetting && gridPerBar == gridSetting && snap == snapSetting) return;
    barsSetting = bars;
    gridSetting = gridPerBar;
    snapSetting = snap;
    barsFound = 0;
    beatsFound.clear();
    followBeats = true;
    reanalyse (false);
}

juce::File AmenProcessor::renderPhraseToFile()
{
    const auto loop = uiLoop;
    amen::Pattern pat;
    if (loop == nullptr || loop->numSlices <= 0 || ! engine.snapshot (pat))
        return {};

    const double bpm = tempo();
    const double rate = hostRate > 0.0 ? hostRate : 44100.0;
    std::vector<float> L, R;
    amen::renderPattern (*loop, pat, playParams(), rate, bpm, L, R);
    if (L.empty()) return {};

    const auto gp = genParams();
    const auto name = juce::String ("Amen ") + amen::styleDef (gp.style).name + " " + juce::String (gp.seed) + " "
                    + juce::String (juce::roundToInt (bpm)) + "bpm.wav";
    const auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
    file.deleteFile();

    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    if (stream == nullptr) return {};
    juce::WavAudioFormat wav;
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (rate).withNumChannels (2).withBitsPerSample (24));
    if (writer == nullptr) return {};

    const float* channels[] = { L.data(), R.data() };
    writer->writeFromFloatArrays (channels, 2, (int) L.size());
    writer.reset();
    return file;
}

//==============================================================================
void AmenProcessor::applyPreset (int index)
{
    if (! juce::isPositiveAndBelow (index, kNumPresets)) return;
    currentProgram = index;
    const auto& p = kPresets[index];

    const auto set = [this] (const char* id, float value)
    {
        if (auto* param = apvts.getParameter (id))
            param->setValueNotifyingHost (param->convertTo0to1 (value));
    };
    int phraseIndex = 2;
    for (int i = 0; i < 4; ++i) if (kPhraseChoices[i] == p.phraseBars) phraseIndex = i;

    set ("style", (float) (int) p.style);
    set ("chaos", p.chaos);
    set ("rolls", p.rolls);
    set ("reverse", p.reverse);
    set ("phrase", (float) phraseIndex);
    set ("seed", (float) presetSeed (index));
    set ("evolve", p.evolve ? 1.0f : 0.0f);
    set ("pitch", p.pitch);
    set ("gate", p.gate);
    unlockAll();
}

//==============================================================================
void AmenProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::XmlElement root ("AMEN");
    root.setAttribute ("version", followBeats ? 3 : 2);
    root.setAttribute ("file", loopFile == juce::File() ? juce::String() : loopFile.getFullPathName());
    root.setAttribute ("bars", barsSetting);
    root.setAttribute ("barsfound", barsFound);
    juce::StringArray beats;
    for (double b : beatsFound) beats.add (juce::String (b, 2));
    root.setAttribute ("beats", beats.joinIntoString (" "));
    root.setAttribute ("grid", gridSetting);
    root.setAttribute ("snap", snapSetting);
    root.setAttribute ("dark", darkTheme);
    root.setAttribute ("program", currentProgram);

    juce::String kinds;
    for (int k : kindOverrides) kinds << (k < 0 ? juce::String ("-") : juce::String (k));
    root.setAttribute ("kinds", kinds);

    if (auto params = apvts.copyState().createXml())
        root.addChildElement (params.release());

    amen::Pattern pat;
    if (engine.snapshot (pat))
    {
        auto* locks = root.createNewChildElement ("LOCKS");
        for (int i = 0; i < amen::kMaxSteps; ++i)
        {
            const auto& s = pat.steps[(size_t) i];
            if (! s.locked) continue;
            auto* e = locks->createNewChildElement ("S");
            e->setAttribute ("i", i);          e->setAttribute ("sl", (int) s.slice);
            e->setAttribute ("rp", (int) s.repeats); e->setAttribute ("rv", s.reverse);
            e->setAttribute ("gt", s.gate);    e->setAttribute ("pt", s.pitch);
            e->setAttribute ("pr", s.pitchRamp); e->setAttribute ("gn", s.gain);
            e->setAttribute ("sh", s.shift);
        }
    }
    copyXmlToBinary (root, dest);
}

void AmenProcessor::setStateInformation (const void* data, int size)
{
    const auto root = getXmlFromBinary (data, size);
    if (root == nullptr || ! root->hasTagName ("AMEN")) return;

    if (auto* params = root->getChildByName (apvts.state.getType()))
        apvts.replaceState (juce::ValueTree::fromXml (*params));

    barsSetting = juce::jlimit (0, 8, root->getIntAttribute ("bars", 0));
    gridSetting = root->getIntAttribute ("grid", 16);
    if (gridSetting != 8 && gridSetting != 16 && gridSetting != 32) gridSetting = 16;
    snapSetting = root->getBoolAttribute ("snap", true);
    darkTheme = root->getBoolAttribute ("dark", true);
    currentProgram = juce::jlimit (0, kNumPresets - 1, root->getIntAttribute ("program", currentProgram));

    const auto kinds = root->getStringAttribute ("kinds");
    kindOverrides.clear();
    for (int i = 0; i < kinds.length(); ++i)
        kindOverrides.push_back (kinds[i] == '-' ? -1 : juce::jlimit (0, 3, (int) (kinds[i] - '0')));

    auto savedKindList = kindOverrides;
    const auto path = root->getStringAttribute ("file");
    missing.clear();
    bool loaded = false;
    if (path.isNotEmpty())
    {
        loaded = loadFile (juce::File (path));          // clears kinds and locks
        if (! loaded) missing = juce::File (path).getFileName();
        problem.clear();                                // the panel shows it as missing instead
    }
    if (! loaded)
    {
        loadDemo();
        if (path.isNotEmpty()) savedKindList.clear();   // they belonged to the missing file
    }

    // Slices used to be numbered by grid position. Now there is one per hit, so find the hit each
    // old number falls in.
    const bool version1 = root->getIntAttribute ("version", 1) < 2;
    const auto fromVersion1 = [this] (int old)
    {
        int found = 0;
        for (int i = 0; i < uiLoop->numSlices && uiLoop->slices[(size_t) i].slot <= old; ++i) found = i;
        return found;
    };
    int bars = root->getIntAttribute ("barsfound", 0);
    if (version1 && uiLoop != nullptr) bars = barsInVersion1 (uiLoop->length() / uiLoop->rate);
    if (root->getIntAttribute ("version", 1) < 3) { followBeats = false; beatsFound.clear(); }
    else if (loaded)
    {
        beatsFound.clear();
        for (const auto& b : juce::StringArray::fromTokens (root->getStringAttribute ("beats"), " ", ""))
            if (const double at = b.getDoubleValue(); at >= 0.0 && at < 1.0e8 && (beatsFound.empty() || at > beatsFound.back() + 64.0)) beatsFound.push_back (at);
        if (beatsFound.size() % 4 != 1) beatsFound.clear();
    }
    if (barsSetting == 0 && bars > 0 && uiLoop != nullptr)
    {
        barsFound = juce::jlimit (1, 8, bars);
        reanalyse (false);
    }
    if (version1 && uiLoop != nullptr)
    {
        std::vector<int> moved ((size_t) uiLoop->numSlices, -1);
        for (int i = 0; i < uiLoop->numSlices; ++i)
            if (const int slot = uiLoop->slices[(size_t) i].slot; slot < (int) savedKindList.size())
                moved[(size_t) i] = savedKindList[(size_t) slot];
        kindOverrides = moved;
    }
    else kindOverrides = savedKindList;
    reanalyse (true);

    unlockAll();
    if (auto* locks = root->getChildByName ("LOCKS"))
    {
        for (auto* e : locks->getChildWithTagNameIterator ("S"))
        {
            amen::Step s;
            s.slice = (int16_t) juce::jlimit (amen::kCut, amen::kMaxSlices - 1, e->getIntAttribute ("sl", amen::kTie));
            if (version1 && s.slice >= 0 && uiLoop != nullptr) s.slice = (int16_t) fromVersion1 (s.slice);
            s.repeats = (uint8_t) juce::jlimit (1, 8, e->getIntAttribute ("rp", 1));
            s.reverse = e->getBoolAttribute ("rv", false);
            s.gate = (float) juce::jlimit (0.05, 1.0, e->getDoubleAttribute ("gt", 1.0));
            s.pitch = (float) juce::jlimit (-24.0, 24.0, e->getDoubleAttribute ("pt", 0.0));
            s.pitchRamp = (float) juce::jlimit (-12.0, 12.0, e->getDoubleAttribute ("pr", 0.0));
            s.gain = (float) juce::jlimit (0.0, 2.0, e->getDoubleAttribute ("gn", 1.0));
            s.shift = (float) juce::jlimit (-0.5, 0.5, e->getDoubleAttribute ("sh", 0.0));
            editStep (e->getIntAttribute ("i", -1), s);
        }
    }
}

juce::AudioProcessorEditor* AmenProcessor::createEditor() { return new AmenEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new AmenProcessor(); }
